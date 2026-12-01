// Spec-derived regression test for issue #9915.
//
// SPEC §26.5 rule 2 (v0.361): "Through a type name (§2.7 rule 1) the chain
// resolves against the type's nested types, enum constants and static
// members, declared or inherited — and a call or read `T.M` that none of
// them supplies names no member and is the same compile error: an instance
// method of the name does not supply it, there being no receiver, and an
// extension does not, extensions having no static-invocation form (rule 4).
// The type-qualified references §27.6 forms over an instance property or an
// extension method (`string.Length`, `IEnumerable<int>.Count`) are
// formations, not such accesses, and are unaffected."
//
// The §27.6 exemption names an instance PROPERTY (and an extension method) —
// a FIELD is neither, so `Box.field` and `Box.field := 3` name no member and
// are compile errors at the name. The instance-PROPERTY sibling of this
// defect is #9870 (a write through a type name to an instance property);
// this file is the FIELD half.
//
// THE DEFECT (silent acceptance): a read or a write of an INSTANCE FIELD
// through a USER type name compiled. Codegen found no storage location for
// the access: the read degraded to a zero value and the write was dropped,
// each with only an `internal:` warning (#2434 / #4045) — and the increment
// spelling printed NOTHING at all. MEASURED on the base r30-c1
// (`ff53e1e85`), `bezelc -c`:
//
//     var x := Box.field;   -> exit 0, ONE diagnostic, and it is a WARNING:
//                               "internal: lowerLocalDecl's initializer
//                                expression failed to lower to a value for
//                                this local's slot (degraded to a
//                                zero-initialized value) — #2434"
//     Box.field := 3;       -> exit 0, ONE diagnostic, and it is a WARNING:
//                               "internal: assignment target lvalue address
//                                failed to resolve (store dropped — target
//                                retains its previous value) — #4045"
//     Box.field += 1;       -> exit 0, the same #4045 warning
//     Box.field++;         -> exit 0, NO diagnostic at all
//
// Every row below is RED on the pre-fix compiler (the program COMPILED) and
// GREEN with the fix (rejected with the specific diagnostic). The one
// boundary control is the STATIC field through the same type name — the
// admitting twin §26.5 rule 2's own list reaches — which must keep
// compiling AND running.
#include <initializer_list>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's own program: a class with a public INSTANCE field, and the
// generic head of #9884's shape beside it.
const char* kProgram =
    "module M;\n"
    "class Box\n"
    "  public field: int;\n"
    "  public static method Bump(ref x: int)\n"
    "    x := x + 1;\n"
    "  end Bump;\n"
    "end Box;\n"
    "class G<T>\n"
    "  public field: int;\n"
    "end G;\n"
    "class C\n"
    "  public static method Main(): int\n"
    "    %s\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The STATIC-field twin of the same shape: §26.5 rule 2's own list reaches
// "static members", so `Box.counter` and `Box.counter := …` keep compiling
// — and the program RUNS.
const char* kStaticProgram =
    "module M;\n"
    "class Box\n"
    "  public static counter: int := 0;\n"
    "end Box;\n"
    "class C\n"
    "  public static method Main(): int\n"
    "    var i := 0;\n"
    "    var sum := 0;\n"
    "    while i < 200 do\n"
    "      Box.counter := Box.counter + 1;\n"
    "      sum := sum + Box.counter;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(sum);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

std::string with(const char* tmpl, const char* stmt) {
    std::string out(tmpl);
    const std::string needle = "%s";
    const size_t at = out.find(needle);
    if (at != std::string::npos) out.replace(at, needle.size(), stmt);
    return out;
}

// Every diagnostic's text, one per line — the input the leak census reads.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The rejection every row below asserts: the driver rejected the program at
// compile time (a real source location — not a crash, a timeout or a
// signal), and one of its diagnostics is an ERROR carrying the SPECIFIC
// text — and not the base's `internal:` #2434 / #4045 WARNING.
bool rejectedWith(const char* stmt,
                  std::initializer_list<const char*> needles) {
    JitResult r = runAot(with(kProgram, stmt));
    if (!failedAtCompileTimeWithRealLocation(r)) return false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        bool all = true;
        for (const char* n : needles)
            if (d.message.find(n) == std::string::npos) { all = false; break; }
        if (all) return true;
    }
    return false;
}

// The needles of the rejection: the type name, the member kind, §26.5 rule 2
// and §27.6 (the formation that does NOT apply to a field).
const std::initializer_list<const char*> kFieldNeedles = {
    "cannot access `Box.field` through a type name",
    "`field` is an instance field",
    "through a type name only static members are accessed",
    "26.5 rule 2",
    "27.6"};

// The needles of the CONSTRUCTED GENERIC HEAD's rejection (#9884's shape):
// the same rule, over the instantiated type's own name.
const std::initializer_list<const char*> kGenericNeedles = {
    "cannot access `G.field` through a type name",
    "`field` is an instance field",
    "26.5 rule 2",
    "27.6"};

}  // namespace

// §26.5 rule 2 / §27.6 (v0.361), the issue's repro: the READ of an instance
// field through a user type name. The base compiled it and degraded the
// value to zero.
BEZEL_TEST(sema_type_name_instance_field_9915,
           field_read_rejected_spec_26_5) {
    BEZEL_EXPECT_TRUE(rejectedWith("    var x := Box.field;\n", kFieldNeedles));
}

// §26.5 rule 2 / §27.6 (v0.361), the issue's repro: the WRITE of an
// instance field through a user type name. The base compiled it and dropped
// the store.
BEZEL_TEST(sema_type_name_instance_field_9915,
           field_write_rejected_spec_26_5) {
    BEZEL_EXPECT_TRUE(rejectedWith("    Box.field := 3;\n", kFieldNeedles));
}

// §6.6: the compound-assignment family (`x op= e` is `x := x op e`) reaches
// the same write target and takes the same rejection.
BEZEL_TEST(sema_type_name_instance_field_9915,
           field_compound_assignment_rejected_spec_6_6) {
    BEZEL_EXPECT_TRUE(rejectedWith("    Box.field += 1;\n", kFieldNeedles));
}

// §17.6: "The operand must be an assignable lvalue … Read-only locations
// cannot be incremented." The increment spelling of the same write compiled
// on the base with NO diagnostic at all.
BEZEL_TEST(sema_type_name_instance_field_9915,
           field_increment_rejected_spec_17_6) {
    BEZEL_EXPECT_TRUE(rejectedWith("    Box.field++;\n", kFieldNeedles));
}

// §22.3: a `ref` argument is a write target too, so the same name reached
// through the same type name is the same error.
BEZEL_TEST(sema_type_name_instance_field_9915,
           field_ref_argument_rejected_spec_22_3) {
    BEZEL_EXPECT_TRUE(
        rejectedWith("    Box.Bump(ref Box.field);\n", kFieldNeedles));
}

// §26.5 rule 2 (v0.361) / #9884: a CONSTRUCTED GENERIC HEAD (`G<int>.field`)
// names a type to receive just as `G.field` does, so the same rule answers
// it — the READ and the WRITE.
BEZEL_TEST(sema_type_name_instance_field_9915,
           generic_head_read_and_write_rejected_spec_26_5) {
    BEZEL_EXPECT_TRUE(
        rejectedWith("    var x := G<int>.field;\n", kGenericNeedles));
    BEZEL_EXPECT_TRUE(
        rejectedWith("    G<int>.field := 3;\n", kGenericNeedles));
}

// BOUNDARY CONTROL (the suite's one): the STATIC field through the same type
// name is the admitting twin — §26.5 rule 2's own list reaches "static
// members" — so it must keep compiling AND running. RED under a plausible
// wrong fix: one that rejects every FIELD reached through a type name
// (the static flag ignored), or one that rejects the type-name access
// instead of only the instance-field one.
//
// The program reads and writes the static field 200 times, so the row also
// carries the loop the leak check needs: the value is on stdout (20100 > 255,
// so it cannot be an exit code — §33.3's 8-bit truncation) and the exit code
// is 0.
BEZEL_TEST(sema_type_name_instance_field_9915,
           static_field_through_type_name_stays_admitted_spec_26_5) {
    JitResult r = runAotChecked(kStaticProgram);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "20100\n");
    // LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(diagnosticText(r),
                                                   leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: LeakSanitizer") ==
                      std::string::npos);
}
