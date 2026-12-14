// Regression tests for issue #10244 — a member call on a receiver statically
// typed as the built-in `ISerializer` / `IDeserializer` must reach the
// RECEIVER'S OWN declared member (§11.2), not the built-in format's binder.
//
// Spec §11.2 (v0.361): "A class implements an interface implicitly: by
// declaring matching public members"; stdlib §2.14 (v0.361) declare
// the two agent interfaces and name them the extension point ("custom
// `ISerializer`/`IDeserializer` formats, hand-driven §2.14 conformances").
//
// THE DEFECT. Codegen's built-in arms keyed on the receiver's STATIC TYPE
// NAME alone, so a value stored in an `ISerializer`-typed variable was
// routed to the built-in serializer binder, which then read the USER's
// object as a serializer handle.  MEASURED on the base: the issue's repro
// SEGFAULTED (exit 139) and the `IDeserializer` twin raised "System.
// SerializationException: Truncated binary input reading string length
// (§2.15)" — the user's own member never ran.
//
// THE FIX. The receiver's class vtable carries an itmap (slot 1); a class
// that implements an agent interface carries that interface's per-class
// itable in its itmap, and the call site asks the OBJECT for it: present ⇒
// the class's own §2.14 member runs; absent ⇒ the receiver is a built-in
// format handle and the built-in binder runs, unchanged.
//
// Each row loops 200x inside the program (a one-shot leak repro can hide
// under the sanitizer's noise) and asserts the output exactly — never the
// absence of a crash, which a program that failed to COMPILE would satisfy.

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
// carried no sanitizer report (the ASan/LSan leg the suite's forced-ASan
// sweep turns on).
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

// The §2.14 `ISerializer` surface, member for member (stdlib §2.14).
constexpr const char* kSerializerClass =
    "public class MySer: ISerializer\n"
    "  public method WriteInt(value: long) Console.WriteLine(\"int\"); end WriteInt;\n"
    "  public method WriteUInt(value: ulong) Console.WriteLine(\"uint\"); end WriteUInt;\n"
    "  public method WriteFloat(value: double) Console.WriteLine(\"float\"); end WriteFloat;\n"
    "  public method WriteDecimal(value: decimal) Console.WriteLine(\"dec\"); end WriteDecimal;\n"
    "  public method WriteBool(value: bool) Console.WriteLine(\"bool\"); end WriteBool;\n"
    "  public method WriteString(value: string) Console.WriteLine(\"str:\" + value); end WriteString;\n"
    "  public method WriteChar(value: char) Console.WriteLine(\"char\"); end WriteChar;\n"
    "  public method WriteNull() Console.WriteLine(\"null\"); end WriteNull;\n"
    "  public method BeginObject(fieldCount: int) Console.WriteLine(\"bo\"); end BeginObject;\n"
    "  public method WriteFieldName(name: string) Console.WriteLine(\"fn\"); end WriteFieldName;\n"
    "  public method EndObject() Console.WriteLine(\"eo\"); end EndObject;\n"
    "  public method BeginArray(elementCount: int) Console.WriteLine(\"ba\"); end BeginArray;\n"
    "  public method EndArray() Console.WriteLine(\"ea\"); end EndArray;\n"
    "end MySer;\n";

// The §2.14 `IDeserializer` surface, member for member (stdlib §2.14).
constexpr const char* kDeserializerClass =
    "public class MyDeser: IDeserializer\n"
    "  public method ReadInt(): long return 1; end ReadInt;\n"
    "  public method ReadUInt(): ulong return 2; end ReadUInt;\n"
    "  public method ReadFloat(): double return 3.0; end ReadFloat;\n"
    "  public method ReadDecimal(): decimal return 4m; end ReadDecimal;\n"
    "  public method ReadBool(): bool return true; end ReadBool;\n"
    "  public method ReadString(): string return \"mine\"; end ReadString;\n"
    "  public method ReadChar(): char return 'x'; end ReadChar;\n"
    "  public method TryReadNull(): bool return false; end TryReadNull;\n"
    "  public method BeginObject(): int return 7; end BeginObject;\n"
    "  public method ReadFieldName(): string return \"fn\"; end ReadFieldName;\n"
    "  public method SkipValue() Console.WriteLine(\"skip\"); end SkipValue;\n"
    "  public method EndObject() Console.WriteLine(\"eo\"); end EndObject;\n"
    "  public method BeginArray(): int return 9; end BeginArray;\n"
    "  public method HasMoreElements(): bool return false; end HasMoreElements;\n"
    "  public method EndArray() Console.WriteLine(\"ea\"); end EndArray;\n"
    "end MyDeser;\n";

// The §2.14 `ISerializer` surface, member for member, held by a GENERIC BASE
// whose `WriteInt` takes the BASE'S OWN type parameter (stdlib §2.14).  The
// other twelve members do not mention `T`, so they are the same at every
// instantiation.
//
// §12.1 (v0.361): "the base's virtual members, substituted at the derived
// class's base clause (§14.1)"; §14.1 (v0.361): "A generic type is
// instantiated by being named, not only by being constructed: … in a base
// clause or interface list".  So `GBase<long>` is an instantiation and its
// `WriteInt` is `WriteInt(value: long)` — the §2.14 signature.
constexpr const char* kGenericBaseSerializerClass =
    "public class GBase<T>\n"
    "  public method WriteInt(value: T) Console.WriteLine(\"int\"); end WriteInt;\n"
    "  public method WriteUInt(value: ulong) Console.WriteLine(\"uint\"); end WriteUInt;\n"
    "  public method WriteFloat(value: double) Console.WriteLine(\"float\"); end WriteFloat;\n"
    "  public method WriteDecimal(value: decimal) Console.WriteLine(\"dec\"); end WriteDecimal;\n"
    "  public method WriteBool(value: bool) Console.WriteLine(\"bool\"); end WriteBool;\n"
    "  public method WriteString(value: string) Console.WriteLine(\"str:\" + value); end WriteString;\n"
    "  public method WriteChar(value: char) Console.WriteLine(\"char\"); end WriteChar;\n"
    "  public method WriteNull() Console.WriteLine(\"null\"); end WriteNull;\n"
    "  public method BeginObject(fieldCount: int) Console.WriteLine(\"bo\"); end BeginObject;\n"
    "  public method WriteFieldName(name: string) Console.WriteLine(\"fn\"); end WriteFieldName;\n"
    "  public method EndObject() Console.WriteLine(\"eo\"); end EndObject;\n"
    "  public method BeginArray(elementCount: int) Console.WriteLine(\"ba\"); end BeginArray;\n"
    "  public method EndArray() Console.WriteLine(\"ea\"); end EndArray;\n"
    "end GBase;\n";

// The §2.14 `ISerializer` surface, member for member, held by a VIRTUAL BASE
// (stdlib §2.14).  Every member is declared `virtual`, so a derived class may
// `override` it — §12.1 (v0.361): "To override a virtual member in a derived
// class, mark the matching member `override`".
//
// The shape is the one the fix-forward's defect needs: a class that inherits
// the §2.14 surface from a base and OVERRIDES one of its members.  §12.1
// (v0.361): "an override matches against the *nearest* overridden
// declaration" — so the overriding member is the one that matches, and
// §14.2 rule 1 (v0.361) ("inherited (a base class declares them)") is what
// lets the other twelve be satisfied by the base.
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

// The §5.1 refusal at an agent-interface-typed CALL SITE: the program must
// be rejected, and the diagnostic must be the compiler's own §5.1 sentence
// with the §5.1 sub-rule that fired.
//
// §5.1 (v0.361): "between integers and `bool` is never implicit"; "Between
// signed and unsigned types of the same or narrower width (e.g. `int → uint`,
// `uint → int`, `short → ushort`) … is never implicit".
void expectRefusedWithSection51(const JitResult& r, const char* member,
                                 const char* reason) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    // `r.ran == false` alone cannot tell a rejection from a crash / signal /
    // timeout / ASan report (#3892), so the row pins the real source
    // location of the diagnostic and its text.
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§5.1"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, member));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, reason));
}

}  // namespace

// The issue's literal repro: a user class that FULLY implements the built-in
// `ISerializer`, reached through an `ISerializer`-typed variable.  §11.2 — the
// call reaches `MySer.WriteString`, so the program prints `str:ab` then
// `done`.  On the base the program SEGFAULTED (exit 139).
BEZEL_TEST(agent_surface_dispatch_10244,
           user_serializer_through_interface_reaches_own_member) {
    const JitResult r = runAot(
        std::string("module M; import System.Serialization;\n") +
        kSerializerClass +
        "public class Program\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      var s: ISerializer := new MySer();\n"
        "      s.WriteString(\"ab\");\n"
        "      Console.WriteLine(\"done\");\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, repeated("str:ab\ndone", 200));
}

// The `IDeserializer` twin (the issue's second repro): the same dispatch with
// a wrong VALUE instead of a crash — the built-in binder read the user's
// object as a binary stream.  The user's own `ReadString` must run.
BEZEL_TEST(agent_surface_dispatch_10244,
           user_deserializer_through_interface_reaches_own_member) {
    const JitResult r = runAot(
        std::string("module M; import System.Serialization;\n") +
        kDeserializerClass +
        "public class Program\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      var d: IDeserializer := new MyDeser();\n"
        "      var t := d.ReadString();\n"
        "      Console.WriteLine(t);\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, repeated("mine", 200));
}

// ---------------------------------------------------------------------------
// #10244 fix-forward: the §11.2 conformance walk resolves an INHERITED
// member's signature AT THE DERIVED CLASS'S BASE CLAUSE.
//
// §12.1 (v0.361): "the base's virtual members, substituted at the derived
// class's base clause (§14.1)".  §14.1 (v0.361): "A generic type is
// instantiated by being named, not only by being constructed: … in a base
// clause or interface list".  §11.2 (v0.361): "parameter types that are
// exactly equal under the interface's substitution".  §14.2 rule 1 (v0.361):
// "Implementation may be direct (the class declares the matching members),
// inherited (a base class declares them), or compiler-generated".
//
// THE SHAPE.  `class MySer: GBase<long>, ISerializer` over
// `GBase<T> { method WriteInt(value: T) }`: the base clause names the
// instantiation `GBase<long>`, so the inherited `WriteInt` IS
// `WriteInt(value: long)` — the §2.14 signature — and the class implements
// the interface.
//
// THE ORACLE.  The class is ADMITTED and the user's own member RUNS: the
// program prints `str:ab` then `done`, 200 times.  Before the fix the class
// was REFUSED with a diagnostic asserting a signature mismatch that did not
// exist; on the base (which has no §11.2 conformance check at all) the
// program compiled and SEGFAULTED.  So this row is RED on both arms, and it
// pins the OUTPUT — never the absence of a crash.
BEZEL_TEST(agent_surface_dispatch_10244,
           serializer_over_a_generic_base_at_long_reaches_own_member) {
    const JitResult r = runAot(
        std::string("module M; import System.Serialization;\n") +
        kGenericBaseSerializerClass +
        "public class MySer: GBase<long>, ISerializer\n"
        "end MySer;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      var s: ISerializer := new MySer();\n"
        "      s.WriteString(\"ab\");\n"
        "      Console.WriteLine(\"done\");\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, repeated("str:ab\ndone", 200));
}

// The CROSS-MODULE twin of the row above: the generic base is an IMPORTED
// class, so its `WriteInt(value: T)` is read through the SYMBOL face (an
// imported member carries no AST declaration) and the base clause's
// substitution must still be applied to it.
//
// MEASURED: before the fix the importer was REFUSED with the same §11.2
// diagnostic; on the base the program SEGFAULTED.
BEZEL_TEST(agent_surface_dispatch_10244,
           serializer_over_an_imported_generic_base_at_long_reaches_own_member) {
    const std::string lib =
        std::string("module LibG; import System.Serialization;\n") +
        kGenericBaseSerializerClass;
    const std::string app =
        "module App; import LibG; import System.Serialization;\n"
        "public class MySer: GBase<long>, ISerializer\n"
        "end MySer;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      var s: ISerializer := new MySer();\n"
        "      s.WriteString(\"ab\");\n"
        "      Console.WriteLine(\"done\");\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    const JitResult r = runAotModules({ModuleSource{"LibG", lib},
                                        ModuleSource{"App", app}},
                                       "App");
    expectClean(r, repeated("str:ab\ndone", 200));
}

// ---------------------------------------------------------------------------
// #10244 fix-forward: §5.1 AT AN AGENT-INTERFACE-TYPED CALL SITE.
//
// §5.1 (v0.361) governs the CONVERSION, not the way the callee was found,
// and the built-in agent interfaces carry no user declaration — so the call
// site was never bound to a parameter list and §5.1 was never applied to the
// argument at all.  The DIRECT path (a call on the concrete implementing
// class) and the ORDINARY-INTERFACE path (a call through a user interface)
// both applied it; the agent path admitted what §5.1 forbids and REINTERPRETED
// the value (`-1` printed as `uint18446744073709551615`).
//
// THE ORACLE.  The program must be REJECTED, and the diagnostic must be the
// compiler's own §5.1 sentence — the one the direct path and the ordinary
// interface path produce for the same argument.
BEZEL_TEST(agent_surface_dispatch_10244,
           agent_call_site_refuses_a_long_where_the_surface_wants_a_ulong) {
    const JitResult r = runAot(
        std::string("module M; import System.Serialization;\n") +
        kSerializerClass +
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var s: ISerializer := new MySer();\n"
        "    var l: long := -1;\n"
        "    s.WriteUInt(l);\n"
        "    Console.WriteLine(\"done\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectRefusedWithSection51(
        r, "WriteUInt",
        "between signed and unsigned types of the same or narrower width is "
        "never implicit");
}

// The `bool` twin: §5.1 (v0.361) "between integers and `bool` is never
// implicit".
BEZEL_TEST(agent_surface_dispatch_10244,
           agent_call_site_refuses_a_bool_where_the_surface_wants_a_long) {
    const JitResult r = runAot(
        std::string("module M; import System.Serialization;\n") +
        kSerializerClass +
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var s: ISerializer := new MySer();\n"
        "    var b: bool := true;\n"
        "    s.WriteInt(b);\n"
        "    Console.WriteLine(\"done\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectRefusedWithSection51(r, "WriteInt",
                                "between integers and `bool` is never implicit");
}

// ---------------------------------------------------------------------------
// #10244 fix-forward: the §11.2 match must find the MOST-DERIVED member.
//
// THE DEFECT.  The agent-surface matcher walked the class chain but broke only
// the INNER (members) loop, so the OUTER (levels) loop kept going and the
// MOST-BASE matching declaration overwrote the most-derived one.  On a
// `virtual` base whose member is overridden, the itable slot therefore held
// the BASE's function and the call ran the base's body.
//
// THE SPEC.  §12.1 (v0.361): "an override matches against the *nearest*
// overridden declaration"; §12.1 (v0.361): "To override a virtual member in a
// derived class, mark the matching member `override`"; §14.2 rule 1
// (v0.361): "Implementation may be direct (the class declares the matching
// members), inherited (a base class declares them), or compiler-generated".
// The ordinary interface path's own matcher (`findInterfaceImpl`) returns on
// the FIRST match with the chain scanned most-derived first, and the widen
// pass outermost; the agent path now selects the same declaration.
//
// THE ORACLE.  The program is ADMITTED and prints the OVERRIDE's output —
// `subv-int`, not the base's `vbase-int` — plus the inherited member's
// `vbase-str:ab`, then `done`, 200 times.  On the stack's tip the program
// compiles and runs and prints `vbase-int`, so the row is RED there for the
// right reason: the WRONG BODY ran, not a failed compile.
//
// The admitting twins of this shape — a base with NO virtual member, and an
// override reached through the BASE's own type — are NOT here: they are
// green on both arms, so they belong to the conformance corpus (see the
// handback's corpus-candidates).
BEZEL_TEST(agent_surface_dispatch_10244,
           serializer_overriding_a_virtual_base_member_reaches_the_override) {
    const JitResult r = runAot(
        std::string("module M; import System.Serialization;\n") +
        kVirtualBaseSerializerClass +
        "public class SubV: VBase, ISerializer\n"
        "  public override method WriteInt(value: long) Console.WriteLine(\"subv-int\"); end WriteInt;\n"
        "end SubV;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      var s: ISerializer := new SubV();\n"
        "      s.WriteInt(5);\n"
        "      s.WriteString(\"ab\");\n"
        "      Console.WriteLine(\"done\");\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, repeated("subv-int\nvbase-str:ab\ndone", 200));
}

// The TWO-LEVEL chain: the override sits in the MIDDLE class, so the match
// must survive one more level of inheritance.  §12.1 (v0.361) "an override
// matches against the *nearest* overridden declaration" — the nearest
// declaration of `WriteInt` is `MidV`'s, not `VBase`'s.
BEZEL_TEST(agent_surface_dispatch_10244,
           serializer_overriding_a_virtual_base_two_levels_down_reaches_the_override) {
    const JitResult r = runAot(
        std::string("module M; import System.Serialization;\n") +
        kVirtualBaseSerializerClass +
        "public class MidV: VBase\n"
        "  public override method WriteInt(value: long) Console.WriteLine(\"midv-int\"); end WriteInt;\n"
        "end MidV;\n"
        "public class SubV: MidV, ISerializer\n"
        "end SubV;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      var s: ISerializer := new SubV();\n"
        "      s.WriteInt(5);\n"
        "      s.WriteString(\"ab\");\n"
        "      Console.WriteLine(\"done\");\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, repeated("midv-int\nvbase-str:ab\ndone", 200));
}

// The CROSS-MODULE twin: the virtual base is an IMPORTED class, so its
// members are read through the SYMBOL face and the overriding member is the
// importer's own.  §14.2 rule 1 (v0.361) "inherited (a base class declares
// them)" + §12.1 (v0.361) "an override matches against the *nearest*
// overridden declaration".
BEZEL_TEST(agent_surface_dispatch_10244,
           serializer_overriding_an_imported_virtual_base_member_reaches_the_override) {
    const std::string lib =
        std::string("module LibV; import System.Serialization;\n") +
        kVirtualBaseSerializerClass;
    const std::string app =
        "module App; import LibV; import System.Serialization;\n"
        "public class SubV: VBase, ISerializer\n"
        "  public override method WriteInt(value: long) Console.WriteLine(\"subv-int\"); end WriteInt;\n"
        "end SubV;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      var s: ISerializer := new SubV();\n"
        "      s.WriteInt(5);\n"
        "      s.WriteString(\"ab\");\n"
        "      Console.WriteLine(\"done\");\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    const JitResult r = runAotModules({ModuleSource{"LibV", lib},
                                        ModuleSource{"App", app}},
                                       "App");
    expectClean(r, repeated("subv-int\nvbase-str:ab\ndone", 200));
}
