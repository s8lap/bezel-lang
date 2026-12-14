// Regression tests for issue #10244 — the §11.2 conformance refusal at the
// IMPLEMENTING CLASS for the built-in `ISerializer` / `IDeserializer` agent
// interfaces.
//
// Spec §11.2 (v0.361): "A class implements an interface implicitly: by
// declaring matching public members" and "A mismatch in any position is a
// compile error at the implementing class."  Spec §14.2 rule 1 (v0.361): the
// implementation may be "direct (the class declares the matching members),
// inherited (a base class declares them), or compiler-generated".  Stdlib
// §2.14 / §2.15 (v0.361) declare the two agent surfaces.
//
// THE GAP. The built-in agent interfaces carry NO user declaration, so sema's
// §11.2 walk over an interface's OWN members never sees them: a class that
// listed `ISerializer` and declared NOTHING was admitted, and the call
// through the interface went to the built-in format's binder — which read
// the user's object as a serializer handle.
//
// THE CHECK. The §2.14 surface is stated in the backend, and the
// conformance walk compares the class's own members and then its base
// classes' — an IMPORTED base class included, whose members are read
// through the SYMBOL face (an imported member carries no AST declaration).
//
// Each row below asserts the REFUSAL: the program must not run, the
// diagnostic must carry a real source location, and its text must name the
// class, the interface and the member that is missing or wrong.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The §11.2 refusal's own wording: the class, the interface it lists, and
// the member that is missing / not public / wrongly spelled.
void expectRefusedAtTheClass(const JitResult& r, const char* cls,
                              const char* iface, const char* member) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    // `r.ran == false` alone cannot tell a rejection from a crash / signal /
    // timeout / ASan report (#3892), so the row pins the real source
    // location of the diagnostic and its text.
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, cls));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, iface));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, member));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§11.2"));
}

// The §2.14 `ISerializer` surface, member for member (stdlib §2.14) — the
// one shape a conforming class must spell.  The two rows that perturb the
// surface replace a member rather than adding one: a second member of the
// same name would be an OVERLOAD (§22.6), which is a different shape.
constexpr const char* kSerializerSurface =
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
    "  public method EndArray() Console.WriteLine(\"ea\"); end EndArray;\n";

// The same surface with `WriteInt` spelled at the WRONG parameter type
// (`int` where stdlib §2.14 declares `long`) — the whole surface but that
// one member.
constexpr const char* kSerializerSurfaceWrongWriteInt =
    "  public method WriteInt(value: int) Console.WriteLine(\"int\"); end WriteInt;\n"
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
    "  public method EndArray() Console.WriteLine(\"ea\"); end EndArray;\n";

// The same surface with `EndArray` NOT public — §13.3: every class member
// declares its visibility explicitly, so the keyword is always spelled.
constexpr const char* kSerializerSurfacePrivateEndArray =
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
    "  private method EndArray() Console.WriteLine(\"ea\"); end EndArray;\n";

}  // namespace

// §11.2 / §14.2 rule 1: a class that LISTS `ISerializer` and declares
// NOTHING does not implement it — "A mismatch in any position is a compile
// error at the implementing class".  Before the fix the class was admitted
// and the mis-dispatch was reachable through it.
BEZEL_TEST(agent_surface_conformance_10244,
           serializer_class_declaring_nothing_is_refused_at_the_class) {
    const JitResult r = runAot(
        "module M; import System.Serialization;\n"
        "public class MySer: ISerializer\n"
        "end MySer;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var s: ISerializer := new MySer();\n"
        "    s.WriteString(\"ab\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectRefusedAtTheClass(r, "MySer", "ISerializer", "WriteInt");
}

// §11.2's "matching public members": the member is spelled with the WRONG
// SIGNATURE (`WriteInt(value: int)` where stdlib §2.14 declares
// `WriteInt(value: long)`), so the class does not implement the interface —
// and the refusal must not assert a mismatch that does not exist either way:
// the member IS there, and it is WRONG.
BEZEL_TEST(agent_surface_conformance_10244,
           serializer_class_with_a_wrong_signature_member_is_refused) {
    const JitResult r = runAot(
        std::string("module M; import System.Serialization;\n"
                    "public class MySer: ISerializer\n") +
        kSerializerSurfaceWrongWriteInt +
        "end MySer;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var s: ISerializer := new MySer();\n"
        "    s.WriteString(\"ab\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectRefusedAtTheClass(r, "MySer", "ISerializer", "WriteInt");
}

// §11.2's "matching PUBLIC members" (§13.3: every class member declares its
// visibility explicitly): a member that is not public does not implement the
// interface.
BEZEL_TEST(agent_surface_conformance_10244,
           serializer_class_with_a_non_public_member_is_refused) {
    const JitResult r = runAot(
        std::string("module M; import System.Serialization;\n"
                    "public class MySer: ISerializer\n") +
        kSerializerSurfacePrivateEndArray +
        "end MySer;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var s: ISerializer := new MySer();\n"
        "    s.WriteString(\"ab\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectRefusedAtTheClass(r, "MySer", "ISerializer", "EndArray");
}

// The `IDeserializer` twin (stdlib §2.14): the same refusal, on the read
// surface — a class that lists the interface and declares one member of it.
BEZEL_TEST(agent_surface_conformance_10244,
           deserializer_class_declaring_one_member_is_refused_at_the_class) {
    const JitResult r = runAot(
        "module M; import System.Serialization;\n"
        "public class MyDeser: IDeserializer\n"
        "  public method ReadString(): string\n"
        "    return \"mine\";\n"
        "  end ReadString;\n"
        "end MyDeser;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var d: IDeserializer := new MyDeser();\n"
        "    var t := d.ReadString();\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectRefusedAtTheClass(r, "MyDeser", "IDeserializer", "ReadInt");
}

// ---------------------------------------------------------------------------
// #10244 fix-forward: the §11.2 match compares SOURCE types, and the
// candidate's own type-parameter COUNT.
//
// §11.2 (v0.361): "parameter types that are exactly equal under the
// interface's substitution"; "Parameter types other than the nullability case
// must match exactly"; "Return types must match exactly (no covariance in
// this version)"; and (*Generic members*) "the same number of type parameters
// of its own … A candidate declaring a different number of type parameters of
// its own does not match".
//
// These are UNDER-refusals in the newly added check (the base tree has no
// agent-surface conformance check at all), and they are the reason the
// comparison must be on SOURCE types: `long` and `ulong` are both i64,
// `uint` and `int` are both i32, `char` and `int` are both i32 (§7.1), and
// `string?` and `string` are both a pointer.
//
// Each row asserts the REFUSAL — the class, the interface, the member and
// §11.2 — never merely that the program did not compile.
BEZEL_TEST(agent_surface_conformance_10244,
           serializer_class_declaring_writeuint_at_long_is_refused) {
    // stdlib §2.14 declares `WriteUInt(value: ulong)`; `long` is a different
    // source type (§5.1: "Between signed and unsigned types of the same or
    // narrower width … is never implicit" — and §11.2 demands the source
    // type, not the lowered one, where `long` and `ulong` are both i64).
    const JitResult r = runAot(
        std::string("module M; import System.Serialization;\n"
                    "public class MySer: ISerializer\n") +
        "  public method WriteInt(value: long) Console.WriteLine(\"int\"); end WriteInt;\n"
        "  public method WriteUInt(value: long) Console.WriteLine(\"uint\"); end WriteUInt;\n"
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
        "end MySer;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var s: ISerializer := new MySer();\n"
        "    s.WriteString(\"ab\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectRefusedAtTheClass(r, "MySer", "ISerializer", "WriteUInt");
}

// stdlib §2.14 declares `BeginObject(fieldCount: int)`; `uint` is a different
// source type (`uint` and `int` are both i32).
BEZEL_TEST(agent_surface_conformance_10244,
           serializer_class_declaring_beginobject_at_uint_is_refused) {
    const JitResult r = runAot(
        std::string("module M; import System.Serialization;\n"
                    "public class MySer: ISerializer\n") +
        "  public method WriteInt(value: long) Console.WriteLine(\"int\"); end WriteInt;\n"
        "  public method WriteUInt(value: ulong) Console.WriteLine(\"uint\"); end WriteUInt;\n"
        "  public method WriteFloat(value: double) Console.WriteLine(\"float\"); end WriteFloat;\n"
        "  public method WriteDecimal(value: decimal) Console.WriteLine(\"dec\"); end WriteDecimal;\n"
        "  public method WriteBool(value: bool) Console.WriteLine(\"bool\"); end WriteBool;\n"
        "  public method WriteString(value: string) Console.WriteLine(\"str:\" + value); end WriteString;\n"
        "  public method WriteChar(value: char) Console.WriteLine(\"char\"); end WriteChar;\n"
        "  public method WriteNull() Console.WriteLine(\"null\"); end WriteNull;\n"
        "  public method BeginObject(fieldCount: uint) Console.WriteLine(\"bo\"); end BeginObject;\n"
        "  public method WriteFieldName(name: string) Console.WriteLine(\"fn\"); end WriteFieldName;\n"
        "  public method EndObject() Console.WriteLine(\"eo\"); end EndObject;\n"
        "  public method BeginArray(elementCount: int) Console.WriteLine(\"ba\"); end BeginArray;\n"
        "  public method EndArray() Console.WriteLine(\"ea\"); end EndArray;\n"
        "end MySer;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var s: ISerializer := new MySer();\n"
        "    s.WriteString(\"ab\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectRefusedAtTheClass(r, "MySer", "ISerializer", "BeginObject");
}

// §11.2 (*Generic members*): "the same number of type parameters of its own"
// — the §2.14 surface members declare NONE, so a candidate that declares one
// does not match.
BEZEL_TEST(agent_surface_conformance_10244,
           serializer_class_declaring_a_generic_writeint_is_refused) {
    const JitResult r = runAot(
        std::string("module M; import System.Serialization;\n"
                    "public class MySer: ISerializer\n"
                    "  public method WriteInt<T>(value: long) Console.WriteLine(\"int\"); end WriteInt;\n") +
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
        "end MySer;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var s: ISerializer := new MySer();\n"
        "    s.WriteString(\"ab\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectRefusedAtTheClass(r, "MySer", "ISerializer", "WriteInt");
}

// THE OVER-REFUSAL GUARD.  §11.2 (v0.361): "The match is judged at the
// implementing type's declaration with its own type parameters abstract, never
// per instantiation: on `class BoxM<T>: IRecM`, `property Rec: T` does not
// match `Rec: int`".  So `class MySer<T>` whose `WriteInt` takes the CLASS'S
// OWN `T` does NOT implement `ISerializer` (the §2.14 surface requires
// `WriteInt(value: long)`), and the refusal is CORRECT.
//
// ⇒ This row is the mirror of the generic-BASE row: the base clause's
// substitution applies to the BASE's type parameters, never to the
// implementing class's own.
BEZEL_TEST(agent_surface_conformance_10244,
           serializer_class_using_its_own_type_parameter_is_refused) {
    const JitResult r = runAot(
        "module M; import System.Serialization;\n"
        "public class MySer<T>: ISerializer\n"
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
        "end MySer;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectRefusedAtTheClass(r, "MySer", "ISerializer", "WriteInt");
}

// §11.2 rule 2: "Return types must match exactly (no covariance in this
// version)" — stdlib §2.14 declares `ReadString(): string`, and a nullable
// `string?` is a different source type (though both lower to a pointer).
BEZEL_TEST(agent_surface_conformance_10244,
           deserializer_class_declaring_a_nullable_readstring_is_refused) {
    const JitResult r = runAot(
        "module M; import System.Serialization;\n"
        "public class MyDeser: IDeserializer\n"
        "  public method ReadInt(): long return 1; end ReadInt;\n"
        "  public method ReadUInt(): ulong return 2; end ReadUInt;\n"
        "  public method ReadFloat(): double return 3.0; end ReadFloat;\n"
        "  public method ReadDecimal(): decimal return 4m; end ReadDecimal;\n"
        "  public method ReadBool(): bool return true; end ReadBool;\n"
        "  public method ReadString(): string? return \"mine\"; end ReadString;\n"
        "  public method ReadChar(): char return 'x'; end ReadChar;\n"
        "  public method TryReadNull(): bool return false; end TryReadNull;\n"
        "  public method BeginObject(): int return 7; end BeginObject;\n"
        "  public method ReadFieldName(): string return \"fn\"; end ReadFieldName;\n"
        "  public method SkipValue() end SkipValue;\n"
        "  public method EndObject() end EndObject;\n"
        "  public method BeginArray(): int return 9; end BeginArray;\n"
        "  public method HasMoreElements(): bool return false; end HasMoreElements;\n"
        "  public method EndArray() end EndArray;\n"
        "end MyDeser;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var d: IDeserializer := new MyDeser();\n"
        "    var t := d.ReadString();\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectRefusedAtTheClass(r, "MyDeser", "IDeserializer", "ReadString");
}
