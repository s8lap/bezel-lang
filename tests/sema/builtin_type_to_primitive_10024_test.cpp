// fix #10024 — a declaration-less BUILT-IN stdlib type that none of the
// class-to-primitive name tables owns (`Encoding`, `TextReader`, `TextWriter`,
// `Type`, `OwningSlotMap<T>`, `Stream`, ...) is implicitly converted to a
// PRIMITIVE at an ordinary assignment (`var n: int := x`).
//
// §5.1 (v0.361) lists the implicit conversions and its table is CLOSED: the
// numeric rows, the nullable rows and the reference conversions (identity,
// class to base class up to `Object`, any type to `Object`, a type to an
// interface it implements, interface to extended interface, a type parameter
// to its bound, the variance-induced ones). There is NO row with a class,
// interface or record source and a primitive target, so a stdlib reference
// type converts to a primitive nowhere (stdlib §3.2 `Encoding`, §7.1
// `Stream`, §7.4 `TextReader` / `TextWriter`, §2.13 `Type`, §4.21
// `OwningSlotMap<T>`).
//
// MEASURED on the base (r30-c1 @ cf992de2e, which carries #9975 / #9986's two
// NAME-KEYED arms), `var n: int := x;` over a parameter `x`:
//   * `Encoding`, `TextReader`, `TextWriter`, `Type`, `OwningSlotMap<int>`:
//     compiled CLEAN (exit 0, no diagnostic) — the `int` slot held the
//     object's address;
//   * `Stream`: the IR verifier aborted the compile ("Function return type
//     does not match operand type of return inst!").
//
// THE CAUSE. Each of these has `declaration == nullptr` (so #1178's mixed
// class/primitive gate misses it) and is a member of NONE of the registry
// tables the later arms key on (`isHeapPointerReferenceBuiltin` for #4733 /
// #4760, `isReservedBuiltinTypeName` for #4767, `isBuiltinExceptionName`), so
// it fell through every arm to the catch-all accept. #9975 and #9986 closed the
// same hole for ONE name each; the fix is a single predicate over
// `isBuiltinTypeName`, the resolver's own authority.
//
// RED WITHOUT THE FIX: every row asserts the SPECIFIC §5.1 diagnostic AND the
// line it is reported at. On the base the first row compiles and RUNS and the
// second dies in the IR verifier, so neither would pass a bare
// `failedAtCompileTimeWithRealLocation` for the right reason.

#include <regex>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::diagnosticMessageContains;

namespace {

// The 1-based SOURCE LINE the diagnostic carrying `needle` was reported at.
// `runAot` packs the driver's captured stderr into ONE Diagnostic, so the
// location is read out of the text: the driver's own `<path>:<line>:<col>: `
// prefix, scanning BACKWARD from the needle. 0 means "not found", which the
// caller turns into a failed assertion rather than a vacuous pass.
unsigned lineOfDiagnosticContaining(const JitResult& r, const std::string& needle) {
    static const std::regex kLoc(R"(:(\d+):(\d+): )");
    for (const auto& d : r.diagnostics.diagnostics()) {
        const std::size_t at = d.message.find(needle);
        if (at == std::string::npos) continue;
        std::smatch m;
        std::sregex_iterator it(d.message.begin(), d.message.begin() + at, kLoc);
        std::sregex_iterator end;
        if (it == end) continue;
        for (; it != end; ++it) m = *it;
        return static_cast<unsigned>(std::stoi(m[1].str()));
    }
    return 0u;
}

std::string needleFor(const char* typeName) {
    return std::string("the source is the built-in type `") + typeName + "`";
}

void expectRefusedAt(const JitResult& r, const char* typeName, unsigned line) {
    const std::string needle = needleFor(typeName);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, needle.c_str()));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "\xC2\xA7""5.1"));
    BEZEL_EXPECT_EQ(lineOfDiagnosticContaining(r, needle), line);
}

}  // namespace

// The issue's literal repro for the silent shape: `Encoding` read into an
// `int`. §5.1 has no class-to-primitive row; on the base this compiled and
// ran.
BEZEL_TEST(sema_builtin_type_to_primitive_10024,
           encoding_to_int_is_refused_spec_5_1) {
    auto r = runAot(R"bzl(module P10024;
public class P
  public static method F(x: Encoding): int
    var n: int := x;
    return n;
  end F;
  public static method Main(): int
    return 0;
  end Main;
end P;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    expectRefusedAt(r, "Encoding", 4u);
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
}

// The issue's literal repro for the crashing shape: `Stream` into an `int`
// reached the IR verifier instead of a diagnostic.
BEZEL_TEST(sema_builtin_type_to_primitive_10024,
           stream_to_int_is_refused_not_an_ir_verifier_abort_spec_5_1) {
    auto r = runAot(R"bzl(module P10024;
public class P
  public static method F(x: Stream): int
    var n: int := x;
    return n;
  end F;
  public static method Main(): int
    return 0;
  end Main;
end P;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    expectRefusedAt(r, "Stream", 4u);
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
}

// The remaining silent members of the issue's sweep — `TextReader`,
// `TextWriter`, `Type`, `OwningSlotMap<int>` — each at a different primitive
// target (`string`, `bool`, `int`, `long`), one method each, so one program
// pins four distinct lines. Each is refused at ITS OWN line with ITS OWN name,
// which a rule keyed on one name (the #9975 / #9986 shape) cannot do.
BEZEL_TEST(sema_builtin_type_to_primitive_10024,
           text_io_type_and_slot_map_to_primitive_are_each_refused_spec_5_1) {
    auto r = runAot(R"bzl(module P10024;
public class P
  public static method A(x: TextReader): string
    var s: string := x;
    return s;
  end A;
  public static method B(x: TextWriter): bool
    var b: bool := x;
    return b;
  end B;
  public static method C(x: Type): int
    var n: int := x;
    return n;
  end C;
  public static method D(x: OwningSlotMap<int>): long
    var n: long := x;
    return n;
  end D;
  public static method Main(): int
    return 0;
  end Main;
end P;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    expectRefusedAt(r, "TextReader", 4u);
    expectRefusedAt(r, "TextWriter", 8u);
    expectRefusedAt(r, "Type", 12u);
    expectRefusedAt(r, "OwningSlotMap", 16u);
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
}
