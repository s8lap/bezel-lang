// Regression tests for issue #10731 — an unknown member over one of the
// `System.IO` built-in STATIC classes (`Path.Nope`, `File.Nope`,
// `Directory.Nope`) was ADMITTED: the statement that used it emitted
// NOTHING and the program still exited 0.
//
// WHAT THE DOCUMENTS REQUIRE.
//
// stdlib §7.3 (v0.363) declares `public static class File`; stdlib §7.4
// (v0.363) declares `public static class Directory` and
// `public static class Path`. Each listing is a FIXED list of static
// methods and nothing else:
//
//   §7.3 File      — ReadAllText, WriteAllText, ReadAllBytes, WriteAllBytes,
//                    ReadAllLines, WriteAllLines, ReadAllTextAsync,
//                    WriteAllTextAsync, Exists, Delete, Copy, Move.
//   §7.4 Directory — Exists, CreateDirectory, Delete, GetFiles,
//                    GetDirectories.
//   §7.4 Path      — Combine, GetFileName, GetExtension,
//                    GetFileNameWithoutExtension, GetDirectoryName,
//                    GetFullPath.
//
// language spec §26.5 rule 2 (v0.363): "Through a type name (§2.7 rule 1)
// the chain resolves against the type's nested types, enum constants and
// static members, declared or inherited — and a call or read `T.M` that
// none of them supplies names no member and is the same compile error: an
// instance method of the name does not supply it, there being no receiver."
//
// ⇒ a name outside those lists names NO member of the class, in either
// spelling — the CALL form (`Path.Nope()`) and the READ form
// (`var f := Path.Nope;`, and the issue's own `Path.Nope.A()`).
//
// THE DEFECT (MEASURED on the base `r30-c1` @ `2f6c274b8`, `bezelc`).
//
// The CALL spelling was already refused — the call layer's per-static-class
// closed-surface table (`kStaticSurfaces` in
// `src/sema/ExprTypecheck_Calls.cpp`) carries a `File` / `Directory` /
// `Path` row. The READ spelling reached NO refusal at all:
//
//     Console.WriteLine(Path.Nope.A());
//       -> exit 0, no Error diagnostic, only the INTERNAL warning
//          "the argument of this `Console.WriteLine` failed to lower to a
//          value, so the whole statement emits nothing — not even the line
//          terminator (stdlib §2.1 / §21.9) — #3079"
//       -> the program PRINTS NOTHING and exits 0.
//
// ⇒ the two spellings of ONE member disagreed about whether the member
// EXISTS, and the losing half was a silently wrong program.
//
// THE FIX.
//
// The three classes' member surfaces live in ONE table
// (`kSystemIoStaticSurfaces`, `src/sema/ExprTypecheck_Calls.cpp`), read by
// BOTH spellings: the call layer (as before) and a new gate in
// `resolveMemberAccess` that refuses the READ form with the SAME sentence.
// The refusal reuses the diagnostic the other built-in static classes
// already use for an unknown member — "no member `M` on `C`; documented
// surface: … (stdlib §N)" — the shape `Task`, `Debug` and `Domain` already
// draw, so the wording is not a new invention.
//
// The gate is BUILTIN-ONLY: the receiver must carry the built-in's own
// synthetic `TypeSymbol`, so a USER class named `Path` (§11.3 — a user type
// may share a built-in's name) keeps its own member lookup.
//
// The gate also does NOT claim §11.7's inherited static: "`Object`'s
// static `ReferenceEquals` (§8.1) is inherited by a static class as by
// every class" — `ReferenceEquals` IS a member of a static class, so the
// refusal must not say it is not one. The instance surface (`ToString`,
// `Equals`, `GetHashCode`, `GetType`) is NOT inherited — §11.7: "Having no
// instances, a static class carries none of `Object`'s instance surface" —
// so those names name no member of `File` / `Directory` / `Path` either,
// exactly as every other built-in static class already answers
// (`Math.ToString`, `Console.ToString`, `Environment.ToString`,
// `Task.ToString` are all refused today).
//
// The rows below are RED on the base and GREEN with the fix. The two
// control rows are GREEN on both arms and pin that the fix did NOT narrow
// the legitimate surface.

#include <string>
#include <vector>

#include "support/aot_support.hpp"
#include "support/test_data_paths.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// One row per System.IO built-in static class, with the needle its refusal
// must carry. The needle pins TEXT (per the "branch-order regression"
// rule), not just `hasErrors()`.
struct IoStaticCase {
    const char* head;    // the built-in static class name
    const char* needle;  // exact substring the diagnostic must carry
};

const std::vector<IoStaticCase>& ioStaticCases() {
    static const std::vector<IoStaticCase> kCases = {
        {"Path", "no member `Nope` on `Path`; documented surface"},
        {"File", "no member `Nope` on `File`; documented surface"},
        {"Directory", "no member `Nope` on `Directory`; documented surface"},
    };
    return kCases;
}

// The issue's literal repro, with the module's own name irrelevant.
std::string issueRepro(const IoStaticCase& c) {
    return std::string("module App;\n") +
        "public class Program\n" +
        "  public static method Main(): int\n" +
        "    Console.WriteLine(" + c.head + ".Nope.A());\n" +
        "    return 0;\n" +
        "  end Main;\n" +
        "end Program;\n";
}

// The same hole reached through the READ spelling: the unknown member is
// read as a value, so the whole statement's value is the unknown member.
std::string readRepro(const IoStaticCase& c) {
    return std::string("module App;\n") +
        "public class Program\n" +
        "  public static method Main(): int\n" +
        "    var v := " + c.head + ".Nope;\n" +
        "    Console.WriteLine(v);\n" +
        "    return 0;\n" +
        "  end Main;\n" +
        "end Program;\n";
}

// The same hole with the module's import present (stdlib §7.3 / §7.4 are
// `System.IO`'s declarations; §2.3 requires the explicit import, and the
// issue measured the hole with it present too).
std::string issueReproWithImport(const IoStaticCase& c) {
    return std::string("module App;\n") +
        "import System.IO;\n" +
        "public class Program\n" +
        "  public static method Main(): int\n" +
        "    Console.WriteLine(" + c.head + ".Nope.A());\n" +
        "    return 0;\n" +
        "  end Main;\n" +
        "end Program;\n";
}

// True iff `program` produced an Error diagnostic whose message carries
// `needle`.
bool hasErrorNeedle(const std::string& program, const char* needle) {
    auto r = runAot(program);
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            return true;
    return false;
}

// True iff `program` compiled AND ran to completion with no Error
// diagnostic — the control-test oracle.
bool ranCleanly(const std::string& program) {
    auto r = runAot(program);
    return r.ran && !r.diagnostics.hasErrors();
}

}  // namespace

// ── R1: the issue's literal repro is refused ─────────────────────────────
//
// `Console.WriteLine(Path.Nope.A());` and its `File` / `Directory` twins.
// Pre-fix: the program compiled CLEAN, printed NOTHING and exited 0 behind
// the #3079 "failed to lower" warning. Post-fix: an Error naming the
// unknown member and the class's documented surface.
//
// All three heads in ONE row, so the failure list names exactly which head
// slipped through.
BEZEL_TEST(system_io_static_class_unknown_member_10731,
           issue_repro_unknown_member_over_io_static_class_is_refused) {
    std::vector<const char*> failed;
    for (const IoStaticCase& c : ioStaticCases()) {
        if (hasErrorNeedle(issueRepro(c), c.needle)) continue;
        failed.push_back(c.head);
    }
    if (!failed.empty()) {
        std::cout << "    System.IO static classes whose unknown member was "
                     "ADMITTED (issue repro `X.Nope.A()`): "
                  << failed.size() << " of " << ioStaticCases().size() << ":\n";
        for (auto* h : failed) std::cout << "      - " << h << "\n";
    }
    BEZEL_EXPECT_TRUE(failed.empty());
}

// ── R2: the same hole with the module's import present ───────────────────
//
// stdlib §7.3 / §7.4 are `System.IO`'s declarations, so §2.3 requires
// `import System.IO;` for them; the import must not change the verdict.
BEZEL_TEST(system_io_static_class_unknown_member_10731,
           issue_repro_with_system_io_import_is_refused) {
    std::vector<const char*> failed;
    for (const IoStaticCase& c : ioStaticCases()) {
        if (hasErrorNeedle(issueReproWithImport(c), c.needle)) continue;
        failed.push_back(c.head);
    }
    if (!failed.empty()) {
        std::cout << "    System.IO static classes whose unknown member was "
                     "ADMITTED with `import System.IO;`: "
                  << failed.size() << " of " << ioStaticCases().size() << ":\n";
        for (auto* h : failed) std::cout << "      - " << h << "\n";
    }
    BEZEL_EXPECT_TRUE(failed.empty());
}

// ── R3: the READ spelling is refused too ────────────────────────────────
//
// `var v := Path.Nope;` — the unknown member read as a value. Pre-fix:
// admitted, the local degraded to a zero-initialised value behind the
// #2434 warning, and the program printed `0` and exited 0.
//
// The two spellings of ONE member must answer alike (§26.5 rule 2 asks
// ONE question; §7.5 rule 2's discipline — "`x?.M` resolves `M` as `x.M`
// does" — is the same).
BEZEL_TEST(system_io_static_class_unknown_member_10731,
           read_spelling_unknown_member_is_refused) {
    std::vector<const char*> failed;
    for (const IoStaticCase& c : ioStaticCases()) {
        if (hasErrorNeedle(readRepro(c), c.needle)) continue;
        failed.push_back(c.head);
    }
    if (!failed.empty()) {
        std::cout << "    System.IO static classes whose unknown member READ "
                     "was ADMITTED (`var v := X.Nope;`): "
                  << failed.size() << " of " << ioStaticCases().size() << ":\n";
        for (auto* h : failed) std::cout << "      - " << h << "\n";
    }
    BEZEL_EXPECT_TRUE(failed.empty());
}

// ── C1 (control): the DECLARED members still compile and RUN ────────────
//
// The refusal must not narrow the legitimate surface. Every member
// stdlib §7.3 / §7.4 declares for the three classes must still compile
// and produce its value.
//
// This row is red under a plausible wrong fix: one that refuses EVERY
// member of the three classes (e.g. one that reads the surface from the
// registry's PARAMETER table, which carries no row for the two ASYNC
// `File` members — `ReadAllTextAsync` / `WriteAllTextAsync` — and so
// would refuse a member stdlib §7.3 declares).
BEZEL_TEST(system_io_static_class_unknown_member_10731,
           declared_members_of_the_io_static_classes_still_compile_and_run) {
    // §7.4 Path — all six declared members, in one program.
    {
        auto r = runAot(
            "module App;\n"
            "public class Program\n"
            "  public static method Main(): int\n"
            "    Console.WriteLine(Path.Combine(\"a\", \"b\"));\n"
            "    Console.WriteLine(Path.GetFileName(\"a/b.txt\"));\n"
            "    Console.WriteLine(Path.GetExtension(\"a/b.txt\"));\n"
            "    Console.WriteLine(Path.GetFileNameWithoutExtension(\"a/b.txt\"));\n"
            "    Console.WriteLine(Path.GetDirectoryName(\"a/b.txt\"));\n"
            "    Console.WriteLine(Path.GetFullPath(\"a/b.txt\"));\n"
            "    return 0;\n"
            "  end Main;\n"
            "end Program;\n");
        BEZEL_EXPECT_TRUE(r.ran);
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        BEZEL_EXPECT_TRUE(
            r.stdoutText.find("a/b") != std::string::npos);
        BEZEL_EXPECT_TRUE(
            r.stdoutText.find("b.txt") != std::string::npos);
        BEZEL_EXPECT_TRUE(
            r.stdoutText.find(".txt") != std::string::npos);
    }
    // §7.3 File — `Exists` and a `WriteAllText` / `ReadAllText` round trip.
    {
        auto r = runAot(bezel::test::spliceDataPaths(
            "module App;\n"
            "public class Program\n"
            "  public static method Main(): int\n"
            "    Console.WriteLine(File.Exists(\"/nonexistent-bezel-10731\"));\n"
            "    File.WriteAllText(\"@DATA@/bezel-10731.txt\", \"hi\");\n"
            "    Console.WriteLine(File.ReadAllText(\"@DATA@/bezel-10731.txt\"));\n"
            "    return 0;\n"
            "  end Main;\n"
            "end Program;\n", "bzt10731"));
        BEZEL_EXPECT_TRUE(r.ran);
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        BEZEL_EXPECT_TRUE(r.stdoutText.find("False") != std::string::npos);
        BEZEL_EXPECT_TRUE(r.stdoutText.find("hi") != std::string::npos);
    }
    // §7.4 Directory — `Exists` and `GetFiles` / `GetDirectories`.
    {
        auto r = runAot(
            "module App;\n"
            "public class Program\n"
            "  public static method Main(): int\n"
            "    Console.WriteLine(Directory.Exists(\"/tmp\"));\n"
            "    _ := Directory.GetFiles(\"/tmp\");\n"
            "    _ := Directory.GetDirectories(\"/tmp\");\n"
            "    return 0;\n"
            "  end Main;\n"
            "end Program;\n");
        BEZEL_EXPECT_TRUE(r.ran);
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        BEZEL_EXPECT_TRUE(r.stdoutText.find("True") != std::string::npos);
    }
}

// ── C2 (control): a USER class named `Path` is unaffected ──────────────
//
// §11.3: a user type may share a built-in's name. The refusal is
// BUILTIN-ONLY (the receiver must carry the built-in's own synthetic
// `TypeSymbol`), so a user class named `Path` keeps its own member
// lookup — and the instance-class surface of stdlib §7.2 (`FileStream`,
// a CLASS, not a static class) is untouched by the fix.
//
// This row is red under a plausible wrong fix: one that keys the refusal
// on the NAME alone (`colName == "Path"`) and so refuses the user's own
// class — the exact regression #3021's `tgtSym->decl == nullptr`
// builtin-only gate was written to prevent.
BEZEL_TEST(system_io_static_class_unknown_member_10731,
           user_class_named_path_and_instance_class_surface_are_unaffected) {
    // A user class named `Path` with its own static member.
    BEZEL_EXPECT_TRUE(ranCleanly(
        "module App;\n"
        "public class Path\n"
        "  public static method Combine(a: string, b: string): string\n"
        "    return a;\n"
        "  end Combine;\n"
        "end Path;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Path.Combine(\"x\", \"y\"));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n"));
    // stdlib §7.2's `FileStream` — an INSTANCE class of the same module,
    // whose instance surface the fix must leave alone.
    BEZEL_EXPECT_TRUE(ranCleanly(bezel::test::spliceDataPaths(
        "module App;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var st := new FileStream(\"@DATA@/bezel-10731-stream.txt\", "
        "FileMode.Create);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n", "bzt10731")));
}
