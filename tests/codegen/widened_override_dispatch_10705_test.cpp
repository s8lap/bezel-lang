// Regression tests for issue #10705 — a WIDENED OVERRIDE
// (`override WriteInt(value: long?)` over `virtual WriteInt(value: long)`)
// is admitted by §12.1 and §11.2, but the dispatch reached the BASE's body:
// the override's body never executed.
//
// Spec §12.1 (v0.361): "Visibility, return type, parameter types, and
// parameter modifiers must match the base member exactly, with one allowance:
// an override may declare a parameter as `T?` where the overridden member
// declares `T` — the same contravariant nullability widening §11.2 grants
// interface implementations"; and "Widening is **monotone down the chain**: an
// override matches against the *nearest* overridden declaration".
// Spec §11.2 (v0.361) rule 1: "An implementation may declare a parameter as
// `T?` where the interface requires `T` (the implementation accepts more
// inputs than the interface promises to pass)".
//
// THE DEFECT. The class's chain presents ONE member for that virtual member
// (§12.1: "an inherited override and the member it overrides being one"), and
// §11.2 judges the interface witness "at the implementing type's declaration",
// where the member is the OVERRIDE.  Codegen's interface-witness selection
// instead scanned the chain with the nullability-widening pass OUTSIDE the
// chain-level loop, so the base's EXACT declaration won the exact-match pass
// and the override was never reached.
//
// MEASURED on the base (r30-c1 @ d9f3baa30, `build/bezelc`, AOT path): the
// issue's own program printed
//     vbase-int
//     done
// instead of
//     subw-int
//     done
// — the admitted override had NO EFFECT (a silent wrong-output defect).
//
// Each row loops 200x inside the program (a one-shot run can hide under the
// sanitizer's noise) and asserts the output EXACTLY — never the absence of a
// crash, which a program that failed to COMPILE would satisfy.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAot;
using bezel::test::runAotModules;

namespace {

// The run's diagnostics, as one text (the sanitizer reports live there).
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The oracle: the program ran, exited 0, printed EXACTLY `out`, and the run
// carried no sanitizer report.
void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    unsigned long long bytes = 0, allocs = 0;
    const bool saw =
        bezel::test::aot_detail::parseLeakSummary(text, bytes, allocs);
    BEZEL_EXPECT_EQ(saw ? allocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(saw ? bytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

std::string repeated(const std::string& line, int n) {
    std::string out;
    for (int i = 0; i < n; ++i) out += line + "\n";
    return out;
}

// The §2.14 `ISerializer` surface, member for member (stdlib §2.14), plus
// the virtual base the override overrides.
constexpr const char* kVirtualBaseSerializerClass =
    "public class VBase\n"
    "  public virtual method WriteInt(value: long) Console.WriteLine(\"vbase-int\"); end WriteInt;\n"
    "  public virtual method WriteUInt(value: ulong) Console.WriteLine(\"vbase-uint\"); end WriteUInt;\n"
    "  public virtual method WriteFloat(value: double) Console.WriteLine(\"vbase-float\"); end WriteFloat;\n"
    "  public virtual method WriteDecimal(value: decimal) Console.WriteLine(\"vbase-dec\"); end WriteDecimal;\n"
    "  public virtual method WriteBool(value: bool) Console.WriteLine(\"vbase-bool\"); end WriteBool;\n"
    "  public virtual method WriteString(value: string) Console.WriteLine(\"vbase-str:\" + value); end WriteString;\n"
    "  public virtual method WriteChar(value: char) Console.WriteLine(\"vbase-char\"); end WriteChar;\n"
    "  public virtual method WriteNull() Console.WriteLine(\"vbase-null\"); end WriteNull;\n"
    "  public virtual method BeginObject(fieldCount: int) Console.WriteLine(\"vbase-bo\"); end BeginObject;\n"
    "  public virtual method WriteFieldName(name: string) Console.WriteLine(\"vbase-fn\"); end WriteFieldName;\n"
    "  public virtual method EndObject() Console.WriteLine(\"vbase-eo\"); end EndObject;\n"
    "  public virtual method BeginArray(elementCount: int) Console.WriteLine(\"vbase-ba\"); end BeginArray;\n"
    "  public virtual method EndArray() Console.WriteLine(\"vbase-ea\"); end EndArray;\n"
    "end VBase;\n";

// The issue's own repro: the WIDENED override, over the agent surface
// (`ISerializer`, stdlib §2.14), across a module boundary — the base is an
// IMPORTED class, so the override is read through the importer's own
// declaration and the base's through the SYMBOL face.
BEZEL_TEST(widened_override_dispatch_10705,
           agent_surface_widened_override_reaches_the_override_body) {
    const std::string lib =
        std::string("module LibW; import System.Serialization;\n") +
        kVirtualBaseSerializerClass;
    const std::string app =
        "module M; import System.Serialization; import LibW;\n"
        "public class SubW: VBase, ISerializer\n"
        "  public override method WriteInt(value: long?) Console.WriteLine(\"subw-int\"); end WriteInt;\n"
        "end SubW;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      var s: ISerializer := new SubW();\n"
        "      s.WriteInt(5);\n"
        "      Console.WriteLine(\"done\");\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    const JitResult r = runAotModules({ModuleSource{"LibW", lib},
                                        ModuleSource{"M", app}},
                                       "M");
    expectClean(r, repeated("subw-int\ndone", 200));
}

// The SAME shape in ONE module: the base class is declared in the compiling
// module, so the base member is read from its own declaration (not through
// the imported symbol face) — the two halves of the witness selection read
// the base member's parameter type by different routes (the local
// declaration's resolved type vs an imported member's `resolvedDeclType`), so
// the shape is pinned on both routes.
BEZEL_TEST(widened_override_dispatch_10705,
           single_module_agent_surface_widened_override_reaches_the_override_body) {
    const std::string app =
        std::string("module M; import System.Serialization;\n") +
        kVirtualBaseSerializerClass +
        "public class SubW: VBase, ISerializer\n"
        "  public override method WriteInt(value: long?) Console.WriteLine(\"subw-int\"); end WriteInt;\n"
        "end SubW;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      var s: ISerializer := new SubW();\n"
        "      s.WriteInt(5);\n"
        "      Console.WriteLine(\"done\");\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    const JitResult r = runAot(app);
    expectClean(r, repeated("subw-int\ndone", 200));
}

// The ORDINARY-interface twin of the row above: the same widened override
// over an ordinary user interface, which the issue's table records as giving
// the base's body on the base too ("the two paths agree").  §11.2's matching
// rule and §12.1's override rule are the same rules on that path — only the
// witness-selection code differs — so the fix covers both.
BEZEL_TEST(widened_override_dispatch_10705,
           ordinary_interface_widened_override_reaches_the_override_body) {
    const std::string lib =
        "module LibW2; import System.Serialization;\n"
        "public class VBase\n"
        "  public virtual method WriteInt(value: long) Console.WriteLine(\"vbase-int\"); end WriteInt;\n"
        "end VBase;\n"
        "public interface IW\n"
        "  method WriteInt(value: long);\n"
        "end IW;\n";
    const std::string app =
        "module M2; import System.Serialization; import LibW2;\n"
        "public class SubW: VBase, IW\n"
        "  public override method WriteInt(value: long?) Console.WriteLine(\"subw-int\"); end WriteInt;\n"
        "end SubW;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      var s: IW := new SubW();\n"
        "      s.WriteInt(5);\n"
        "      Console.WriteLine(\"done\");\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    const JitResult r = runAotModules({ModuleSource{"LibW2", lib},
                                        ModuleSource{"M2", app}},
                                       "M2");
    expectClean(r, repeated("subw-int\ndone", 200));
}

// The INHERITED-OBLIGATION twin: the interface is listed by the BASE class
// (§14.2 rule 1: "inherited (a base class declares them)"), and the widened
// override is declared by the DERIVED class — so the class that implements
// the interface is not the class that declares the override, and the witness
// must still be read "at the implementing type's declaration" (§11.2), which
// is the derived class's, where the member is the override.
BEZEL_TEST(widened_override_dispatch_10705,
           inherited_interface_widened_override_reaches_the_override_body) {
    const std::string app =
        "module M3; import System.Serialization;\n"
        "public interface IW\n"
        "  method WriteInt(value: long);\n"
        "end IW;\n"
        "public class VBase: IW\n"
        "  public virtual method WriteInt(value: long) Console.WriteLine(\"vbase-int\"); end WriteInt;\n"
        "end VBase;\n"
        "public class SubW: VBase\n"
        "  public override method WriteInt(value: long?) Console.WriteLine(\"subw-int\"); end WriteInt;\n"
        "end SubW;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      var s: IW := new SubW();\n"
        "      s.WriteInt(5);\n"
        "      Console.WriteLine(\"done\");\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    const JitResult r = runAot(app);
    expectClean(r, repeated("subw-int\ndone", 200));
}

// The REFERENCE-TYPE twin: the widened parameter is a REFERENCE type
// (`string?` over `string`), which lowers to the same pointer as the base's
// — so no ABI adapter is involved and the witness alone decides the body.
// §11.2 rule 1 admits the widening for a reference type exactly as it does
// for a value type.
BEZEL_TEST(widened_override_dispatch_10705,
           reference_type_widened_override_reaches_the_override_body) {
    const std::string app =
        "module M4;\n"
        "public interface IW\n"
        "  method WriteStr(value: string);\n"
        "end IW;\n"
        "public class VBase\n"
        "  public virtual method WriteStr(value: string) Console.WriteLine(\"vbase-str\"); end WriteStr;\n"
        "end VBase;\n"
        "public class SubW: VBase, IW\n"
        "  public override method WriteStr(value: string?) Console.WriteLine(\"subw-str\"); end WriteStr;\n"
        "end SubW;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      var s: IW := new SubW();\n"
        "      s.WriteStr(\"x\");\n"
        "      Console.WriteLine(\"done\");\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    const JitResult r = runAot(app);
    expectClean(r, repeated("subw-str\ndone", 200));
}

// ── THE THREE-LEVEL CHAIN (the shape a pass-through override makes) ──
//
// §12.1: "An `override` matches exactly one virtual member (an inherited
// override and the member it overrides being one)"; and: "Widening is
// **monotone down the chain**: an override matches against the *nearest*
// overridden declaration".
//
// So in the chain below
//
//     VBase (virtual WriteInt(value: long))
//       -> Mid  (override WriteInt(value: long))   <-- a PASS-THROUGH override
//          -> Leaf (override WriteInt(value: long?)) <-- the widening
//
// the three declarations are ONE member, and the nearest overridden
// declaration of the widening override is `Mid`'s — NOT the base's. The
// interface witness judged "at the implementing type's declaration" (§11.2) is
// therefore the LEAF's override.
//
// MEASURED on the base (r30-c1 @ 9684a7004, AOT path): these programs printed
// `mid-int` (the MIDDLE class's body) instead of `leaf-int` — the override the
// chain presents has NO EFFECT. The same hierarchy dispatched through the
// BASE type (the VTABLE path) printed `leaf-int` on the base, so the two
// dispatch paths of ONE virtual member disagreed.
//
// Each row loops 200x inside the program and asserts the output EXACTLY.

// The ORDINARY user interface, the three-level chain, ONE module.
BEZEL_TEST(widened_override_dispatch_10705,
           ordinary_interface_chain3_widened_override_reaches_the_override_body) {
    const std::string app =
        "module M5;\n"
        "public interface IW\n"
        "  method WriteInt(value: long);\n"
        "end IW;\n"
        "public class VBase\n"
        "  public virtual method WriteInt(value: long) Console.WriteLine(\"vbase-int\"); end WriteInt;\n"
        "end VBase;\n"
        "public class Mid: VBase\n"
        "  public override method WriteInt(value: long) Console.WriteLine(\"mid-int\"); end WriteInt;\n"
        "end Mid;\n"
        "public class Leaf: Mid\n"
        "  public override method WriteInt(value: long?) Console.WriteLine(\"leaf-int\"); end WriteInt;\n"
        "end Leaf;\n"
        "public class SubW: Leaf, IW\n"
        "end SubW;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      var s: IW := new SubW();\n"
        "      s.WriteInt(5);\n"
        "      Console.WriteLine(\"done\");\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    const JitResult r = runAot(app);
    expectClean(r, repeated("leaf-int\ndone", 200));
}

// The AGENT SURFACE (§2.14 `ISerializer`), the three-level chain, ONE module:
// the surface's own matcher reads the member through the symbol face.
BEZEL_TEST(widened_override_dispatch_10705,
           agent_surface_chain3_widened_override_reaches_the_override_body) {
    const std::string app =
        std::string("module M6; import System.Serialization;\n") +
        kVirtualBaseSerializerClass +
        "public class Mid: VBase\n"
        "  public override method WriteInt(value: long) Console.WriteLine(\"mid-int\"); end WriteInt;\n"
        "end Mid;\n"
        "public class Leaf: Mid, ISerializer\n"
        "  public override method WriteInt(value: long?) Console.WriteLine(\"leaf-int\"); end WriteInt;\n"
        "end Leaf;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      var s: ISerializer := new Leaf();\n"
        "      s.WriteInt(5);\n"
        "      Console.WriteLine(\"done\");\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    const JitResult r = runAot(app);
    expectClean(r, repeated("leaf-int\ndone", 200));
}

// The CROSS-MODULE three-level chain: the base and the pass-through override
// are IMPORTED (read through the symbol face), the widening override is
// declared in the compiling module.
BEZEL_TEST(widened_override_dispatch_10705,
           cross_module_chain3_widened_override_reaches_the_override_body) {
    const std::string lib =
        "module LibW3;\n"
        "public class VBase\n"
        "  public virtual method WriteInt(value: long) Console.WriteLine(\"vbase-int\"); end WriteInt;\n"
        "end VBase;\n"
        "public class Mid: VBase\n"
        "  public override method WriteInt(value: long) Console.WriteLine(\"mid-int\"); end WriteInt;\n"
        "end Mid;\n";
    const std::string app =
        "module M7; import LibW3;\n"
        "public interface IW\n"
        "  method WriteInt(value: long);\n"
        "end IW;\n"
        "public class Leaf: Mid\n"
        "  public override method WriteInt(value: long?) Console.WriteLine(\"leaf-int\"); end WriteInt;\n"
        "end Leaf;\n"
        "public class SubW: Leaf, IW\n"
        "end SubW;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      var s: IW := new SubW();\n"
        "      s.WriteInt(5);\n"
        "      Console.WriteLine(\"done\");\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    const JitResult r = runAotModules({ModuleSource{"LibW3", lib},
                                        ModuleSource{"M7", app}},
                                       "M7");
    expectClean(r, repeated("leaf-int\ndone", 200));
}

// The REFERENCE-TYPE twin of the row above: the widened parameter is a
// REFERENCE type (`string?` over `string`), which lowers to the same pointer
// as the base's — so no ABI adapter is involved and the witness alone decides
// the body.
BEZEL_TEST(widened_override_dispatch_10705,
           reference_type_chain3_widened_override_reaches_the_override_body) {
    const std::string app =
        "module M8;\n"
        "public interface IW\n"
        "  method WriteStr(value: string);\n"
        "end IW;\n"
        "public class VBase\n"
        "  public virtual method WriteStr(value: string) Console.WriteLine(\"vbase-str\"); end WriteStr;\n"
        "end VBase;\n"
        "public class Mid: VBase\n"
        "  public override method WriteStr(value: string) Console.WriteLine(\"mid-str\"); end WriteStr;\n"
        "end Mid;\n"
        "public class Leaf: Mid\n"
        "  public override method WriteStr(value: string?) Console.WriteLine(\"leaf-str\"); end WriteStr;\n"
        "end Leaf;\n"
        "public class SubW: Leaf, IW\n"
        "end SubW;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      var s: IW := new SubW();\n"
        "      s.WriteStr(\"x\");\n"
        "      Console.WriteLine(\"done\");\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    const JitResult r = runAot(app);
    expectClean(r, repeated("leaf-str\ndone", 200));
}

}  // namespace
