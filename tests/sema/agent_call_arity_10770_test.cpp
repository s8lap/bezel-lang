// Regression tests for #10770 — an agent (`ISerializer` / `IDeserializer`)
// call with the WRONG ARITY is SILENTLY DROPPED: the call site is never
// arity-checked, so the member NEVER RUNS and the program still exits 0.
//
// WHAT THE DOCUMENTS REQUIRE.
//
// spec §22.5 "Optional parameters and named arguments" (v0.362) is the
// argument-to-parameter BINDING rule every construction site in the language
// reaches through the same binding:
//
//   "Each supplied argument binds exactly one parameter and each parameter is
//    bound by at most one supplied argument … **Every parameter that declares
//    no default must be bound**"
//
// A call that supplies more arguments than the parameter list has binds NO
// parameter for the surplus one, and a call that supplies fewer leaves a
// required parameter unbound: both are compile errors, and the compiler's
// own sentence for them is the shared binder's — "call to `X` supplies N
// argument(s) but the parameter list has M (§22.5)" and "call to `X`:
// required parameter `p` is not supplied (§22.5)".
//
// stdlib §2.14 "Serialization vocabulary" (v0.362) declares the two agent
// interfaces, and their member lists ARE parameter lists:
//
//   public interface ISerializer
//     method WriteInt(value: long);
//     …
//     method WriteNull();
//     …
//   end ISerializer;
//
//   public interface IDeserializer
//     method ReadInt(): long;
//     …
//   end IDeserializer;
//
// ⇒ every WRITE member takes exactly ONE parameter, every READ member takes
// NONE, and neither declares a default.
//
// THE DEFECT.
//
// The built-in agent interfaces carry NO user `TypeDecl`: sema's ordinary
// §14.2 walk over an interface's OWN members never sees them, and they carry
// no `TypeSymbol` at all (`src/sema/Symbol.hpp`, `src/sema/SymbolCollection.cpp`
// — the reason `sema/AgentSurface.hpp` states the §2.14 surface ONCE, in a
// table, for the places that must answer a question about it).
//
// The consequence at a CALL SITE is that the agent path has no `MethodSymbol`,
// no `ast::Param` list and no `checkCallArity` — and §22.5's BINDING never
// ran there.  The call's arity was never checked.
//
// The backend then DROPPED the call rather than mistaking it: codegen's
// agent-surface lowering (`lowerAgentSurfaceCall`,
// `src/codegen/LlvmBackend_Serialization.cpp`) declines a call whose arity
// is not the §2.14 one — `if (call.args.size() != 1 || !call.args[0].value)
// return nullptr;` — so the call emitted NO code at all.
//
// MEASURED on the base (r30-c1 = 34f759066, the published staging build
// `432b68b7c`): the issue's literal repro compiles CLEAN (rc=0), the program
// prints "done" and NOT the member's own output, and the member never runs.
// The SIBLING paths refuse the very same mistake: the DIRECT path (the same
// call on the concrete implementing class) and the ORDINARY-INTERFACE path (a
// user interface) both run the shared §22.5 binder and say
//
//     call to `WriteString` supplies 2 argument(s) but the parameter list has
//     1 (§22.5)
//
// ⇒ THE SAME CALL MUST BE REFUSED ON ALL THREE PATHS, WITH THE SAME
// SENTENCE.  §22.5's rule is the binder's, not a path's.
//
// THE FIX.
//
// The agent call site now runs the SHARED §22.5 binder
// (`ExprTC::bindArgsToParams`) over the §2.14 surface member's DECLARED
// parameter list, read from the shared surface table
// (`sema/AgentSurface.hpp`) — the SAME table the §5.1 argument check and the
// backend's §11.2 conformance check read.  The diagnostic is therefore the
// shared binder's own wording, byte for byte the sibling paths' sentence.
//
// The rows below are all RED on the base (every one of them compiles and runs
// there, or is refused for an unrelated reason) and GREEN with the fix.
//
// The base-green ADMITTING TWINS — the right arity at the same members, and
// the sibling path's identical refusal — are in the lane's
// `corpus-candidates/` directory, because a program that is green on both
// arms is not a gtest row (lane contract §7).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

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

// The program under test: the §2.14 classes plus a `Main` whose body is
// the call shape the row names.
std::string prog(const std::string& decls, const std::string& body) {
    return std::string("module M10770; import System.Serialization;\n") +
           decls + kSerializerClass + kDeserializerClass +
           "\npublic class P\n  public static method Main(): int\n" + body +
           "\n    return 0;\n  end Main;\nend P;\n";
}

// The oracle for a REFUSED call: the program did not run, it was refused at a
// real source location, and the diagnostic is the shared §22.5 binder's own
// sentence.  The message is asserted WHOLE (not a distinctive prefix) so a
// fix that reported a different rule cannot pass the row.
void expectRefused(const bezel::test::JitResult& r, const char* message) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, message));
}

}  // namespace

// ===========================================================================
// THE ISSUE'S OWN SHAPE — two arguments at a one-parameter member.
// ===========================================================================

// `var s: ISerializer := new MySer(); s.WriteString(c, c);`
//
// §2.14 declares `WriteString(value: string)` — ONE parameter — so the second
// argument binds no parameter (§22.5).  The DIRECT path refuses exactly this
// call with "call to `WriteString` supplies 2 argument(s) but the parameter
// list has 1 (§22.5)"; the agent path must say the same thing.
//
// On the base this program COMPILED CLEAN (rc=0), RAN, printed "done" and NOT
// the member's own "str:x" — the call was dropped and the member never ran.
BEZEL_TEST(sema_agent_call_arity_10770,
           agent_write_string_two_args_refused_22_5) {
    auto r = runAot(prog(
        "",
        "    var s: ISerializer := new MySer();\n"
        "    var c: char := 'x';\n"
        "    s.WriteString(c, c);\n"
        "    Console.WriteLine(\"done\");"));
    expectRefused(r,
                   "call to `WriteString` supplies 2 argument(s) but the "
                   "parameter list has 1 (§22.5)");
}

// ===========================================================================
// THE MATRIX — every arity the §2.14 surface distinguishes, on the WRITE
// side and on the READ side.
// ===========================================================================

// TOO FEW arguments at a one-parameter member: §2.14 declares
// `WriteInt(value: long)` and no default, so §22.5's "Every parameter that
// declares no default must be bound" is violated.  The DIRECT path says
// "call to `WriteInt`: required parameter `value` is not supplied (§22.5)".
//
// On the base this program compiled clean and ran — the member never ran.
BEZEL_TEST(sema_agent_call_arity_10770,
           agent_write_int_no_arg_refused_22_5) {
    auto r = runAot(prog(
        "",
        "    var s: ISerializer := new MySer();\n"
        "    s.WriteInt();\n"
        "    Console.WriteLine(\"done\");"));
    expectRefused(r,
                   "call to `WriteInt`: required parameter `value` is not "
                   "supplied (§22.5)");
}

// THREE arguments at a one-parameter member — the same surplus-argument
// refusal as the issue's shape, at a different member.
//
// On the base this program compiled clean and ran — the member never ran.
BEZEL_TEST(sema_agent_call_arity_10770,
           agent_write_char_three_args_refused_22_5) {
    auto r = runAot(prog(
        "",
        "    var s: ISerializer := new MySer();\n"
        "    var c: char := 'x';\n"
        "    s.WriteChar(c, c, c);\n"
        "    Console.WriteLine(\"done\");"));
    expectRefused(r,
                   "call to `WriteChar` supplies 3 argument(s) but the "
                   "parameter list has 1 (§22.5)");
}

// AN ARGUMENT AT A ZERO-PARAMETER member: §2.14 declares `WriteNull()` —
// NO parameter — so an argument binds no parameter (§22.5).  The DIRECT path
// says "call to `WriteNull` supplies 1 argument(s) but the parameter list has
// 0 (§22.5)".
//
// On the base this program compiled clean and ran — the member never ran.
BEZEL_TEST(sema_agent_call_arity_10770,
           agent_write_null_one_arg_refused_22_5) {
    auto r = runAot(prog(
        "",
        "    var s: ISerializer := new MySer();\n"
        "    s.WriteNull(1);\n"
        "    Console.WriteLine(\"done\");"));
    expectRefused(r,
                   "call to `WriteNull` supplies 1 argument(s) but the "
                   "parameter list has 0 (§22.5)");
}

// THE READ SIDE: §2.14 declares `ReadInt(): long` — NO parameter — so an
// argument binds no parameter (§22.5).  The DIRECT path says "call to
// `ReadInt` supplies 1 argument(s) but the parameter list has 0 (§22.5)".
//
// On the base this program was refused for an UNRELATED reason — "`ReadInt`
// on built-in type `IDeserializer` produced no value, so it cannot initialize
// this local" — a §22.5 arity error would have been the right one, and the
// message named no rule at all.  (This row is RED on the base because the
// message is the wrong one, not because the program was accepted.)
BEZEL_TEST(sema_agent_call_arity_10770,
           agent_read_int_one_arg_refused_22_5) {
    auto r = runAot(prog(
        "",
        "    var d: IDeserializer := new MyDeser();\n"
        "    var i := d.ReadInt(1);\n"
        "    Console.WriteLine(\"done\");"));
    expectRefused(r,
                   "call to `ReadInt` supplies 1 argument(s) but the parameter "
                   "list has 0 (§22.5)");
}

// ===========================================================================
// THE RECEIVER'S OWN CLASS DOES NOT DECIDE THE VERDICT.
// ===========================================================================

// The same wrong-arity call at a receiver whose RUNTIME class is the
// built-in `JsonSerializer` (stdlib §2.15) rather than a user class.
//
// The refusal is a SEMANTIC one — it is decided at the call site, by the
// §2.14 surface the receiver's STATIC type declares — so the runtime class
// cannot change it.  A fix that only repaired the user-class arm would leave
// this one silently dropping the call.
//
// On the base this program compiled clean and ran — the member never ran.
BEZEL_TEST(sema_agent_call_arity_10770,
           agent_write_string_two_args_at_a_builtin_serializer_refused_22_5) {
    auto r = runAot(prog(
        "",
        "    var s: ISerializer := new JsonSerializer();\n"
        "    var c: char := 'x';\n"
        "    s.WriteString(c, c);\n"
        "    Console.WriteLine(\"done\");"));
    expectRefused(r,
                   "call to `WriteString` supplies 2 argument(s) but the "
                   "parameter list has 1 (§22.5)");
}
