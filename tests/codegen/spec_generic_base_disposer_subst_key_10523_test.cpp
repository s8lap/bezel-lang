// fix #10523 (§14.1 / §28.9, v0.361): a GENERIC BASE instantiated at two type
// arguments whose substituted field LAYOUTS COINCIDE shared ONE specialized
// base disposer core, so the second instantiation was disposed with the FIRST
// instantiation's field semantics.
//
// THE DEFECT (MEASURED on the base, r30-c1).
// `Emitter::specializedDisposerCoreFor` (src/codegen/LlvmBackend_Disposal.cpp)
// cached the per-instantiation BASE core under
//
//     specializedDisposerCores_[ts][specFieldTys]
//
// where `specFieldTys` is the substituted INSTANCE-STORAGE TYPE sequence —
// the LLVM LAYOUT, not the SUBSTITUTION. Two instantiations of ONE generic
// base whose substituted field types are structurally identical collide in
// that cache even when the fields' RUNTIME SEMANTICS differ:
//
//     Box<T> { public v: T; }   at T = string -> {ptr, i8, ptr}
//                               at T = Res    -> {ptr, i8, ptr}
//
// (a string is a pointer and a class instance is a pointer, and `llvm::Type*`
// are context-unique, so the two sequences are EQUAL). The core's BODY
// classifies each field under the substitution that was active when the core
// was MINTED, so the SECOND instantiation ran the FIRST one's core: the class
// instance in `Box<Res>`'s field was released with STRING semantics — a §28.9
// refcount over-release that TERMINATES the process
// ("bezel: fatal: refcount over-release (string) — two releases for one
// reference", exit 134).
//
// The issue's own `nm` measurement shows the mechanism: ONE
// `bz$Box.1$DisposeCore$baseSpec0` served BOTH instantiations.
//
// THE FIX.
// The cache key carries the SEMANTIC identity of the SUBSTITUTION (§14.1's
// "Instantiation and its site": an instantiation is per TYPE ARGUMENT) beside
// the layout, so two instantiations that share a layout but not a convention
// cannot share a disposer.
//
// THE ORACLE.
//   * ROW 1 — the issue's repro SHAPE, under the ASan/LSan leg: RED on the
//     base (the over-release abort), GREEN with the fix (exit 0, "ok", no
//     leak).
//   * ROW 2 — the issue's own `nm` measurement, mechanised: the object file
//     must carry TWO distinct base-spec cores (one per instantiation), not
//     ONE. RED on the base (one), GREEN with the fix (two).
//
// THE PROGRAM'S SPELLING vs THE ISSUE'S LITERAL REPRO. The issue's repro
// creates the `Res` INSIDE `D2`'s constructor (`base(new Res())`) and stores it
// in `Box`'s NON-`owned` field — a BORROWING class-typed field (§28.5), which
// nothing disposes, so that program leaks one `Res` per iteration BY
// CONSTRUCTION (MEASURED on the base: 3200 B / 200 allocations). This row's
// program keeps the issue's SHAPE (one generic base, two instantiations, the
// same substituted layout, different field conventions) and lets the PROGRAM
// own the instance — `using var res := new Res();` — so the row's leak oracle
// measures the COMPILER and not the repro's own missing `owned`.
//
// REVERT PROOF (FAIL-WITHOUT). `git checkout r30-c1 -- src/codegen/
// LlvmBackend_Disposal.cpp src/codegen/LlvmBackend_impl.hpp` reverts the fix:
// row 1 fails on the over-release abort and row 2 fails on the single core.

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "driver/Driver.hpp"
#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/scratch_dir.hpp"
#include "support/unique_stem.hpp"
#include "test_harness.hpp"

namespace fs = std::filesystem;

using bezel::test::JitResult;

namespace {

using bezel_test::wtScratchDir;

// The whole diagnostics text of a run, for the sanitizer / leak oracles.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, the sanitizer leg really ran (a
// toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The issue's repro SHAPE: ONE generic base `Box<T>` with a `T`-typed field,
// instantiated at TWO type arguments whose substituted field LAYOUTS coincide
// (`string` and `Res` are both a pointer) but whose field CONVENTIONS differ
// (a string field is released as a string; a class-typed field is not
// released at all unless it is `owned`). `D1` is declared FIRST, so the
// string-flavoured core is the one minted FIRST — the order the issue's own
// measurement depends on.
const char* kRepro = R"(
module M;
public class Box<T>
  public v: T;
  public constructor(v: T) this.v := v; end constructor;
end Box;
class D1 : Box<string>
  public constructor() base("q"); end constructor;
end D1;
class D2 : Box<Res>
  public constructor(r: Res) base(r); end constructor;
end D2;
public class Res
  destructor end destructor;
end Res;
class Program
  public static method Main(): int
    var i := 0;
    while i < 200 do
      using var res := new Res();
      using var d1 := new D1();
      using var d2 := new D2(res);
      i := i + 1;
    end;
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)";

// The symbol names in an object file that carry a BASE-SPEC core disposer
// (`bz$<Type>$DisposeCore$baseSpecN`). The issue's own `nm` measurement
// counted ONE of them for the two instantiations.
std::vector<std::string> baseSpecCoreSymbols(const std::string& objPath) {
    std::vector<std::string> out;
    std::string cmd = "nm " + objPath + " 2>/dev/null";
    FILE* fp = popen(cmd.c_str(), "r");
    if (!fp) return out;
    char buf[4096];
    while (std::fgets(buf, sizeof(buf), fp)) {
        std::string line(buf);
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
            line.pop_back();
        if (line.find("DisposeCore$baseSpec") == std::string::npos) continue;
        std::size_t start = line.find_last_not_of(" \t");
        if (start == std::string::npos) continue;
        std::size_t begin = line.find_last_of(" \t", start);
        if (begin == std::string::npos) begin = 0;
        else begin += 1;
        out.push_back(line.substr(begin, start - begin + 1));
    }
    pclose(fp);
    return out;
}

}  // namespace

// ---------------------------------------------------------------------------
// ROW 1 — THE BEHAVIOURAL ORACLE, and the one that is RED on the base.
//
// On the base the two instantiations share ONE base core, so `D2`'s disposal
// runs the STRING-flavoured core: the `Res` instance in `Box<Res>`'s field is
// released as a string — a §28.9 refcount over-release that ABORTS the
// process (exit 134, "bezel: fatal: refcount over-release (string) — two
// releases for one reference; terminating per §28.9").
//
// RED on the base (the abort), GREEN with the fix (exit 0, "ok", no leak).
//
// The 200 iterations are the LEAK AMPLIFIER: a one-shot repro can hide under
// the sanitizer's noise, and the loop is also what makes the base's abort
// deterministic (the over-release fires on the FIRST iteration).
// ---------------------------------------------------------------------------
BEZEL_TEST(spec_generic_base_disposer_subst_key_10523,
           two_instantiations_with_the_same_layout_do_not_share_a_base_core) {
    auto r = bezel::test::runAotChecked(kRepro);
    const std::string text = diagnosticText(r);
    if (text.find("refcount over-release") != std::string::npos)
        std::cout << "    [ OVER-RELEASE ] " << text << "\n";
    didNotCrash(r, 0, "ok\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// ROW 2 — THE ISSUE'S OWN `nm` MEASUREMENT, mechanised.
//
// The issue measured ONE `bz$Box.1$DisposeCore$baseSpec0` in the linked
// executable and read it as the mechanism: one core serving both
// instantiations. With the fix each instantiation gets its OWN base core, so
// the object file must carry TWO of them.
//
// RED on the base (one), GREEN with the fix (two).
// ---------------------------------------------------------------------------
BEZEL_TEST(spec_generic_base_disposer_subst_key_10523,
           each_instantiation_mints_its_own_base_spec_core) {
    auto dir = wtScratchDir("wt-10523");
    std::string stem = unique_stem("bezel_10523_");
    std::string srcPath = (dir / (stem + ".bzl")).string();
    std::string objPath = (dir / (stem + ".o")).string();
    {
        std::ofstream out(srcPath);
        out << kRepro;
    }
    bezel::Driver driver;
    bezel::CompileResult cr = driver.compileObject(srcPath, objPath, {});
    BEZEL_EXPECT_TRUE(cr.success);
    if (!cr.success) return;
    const std::vector<std::string> syms = baseSpecCoreSymbols(objPath);
    for (const std::string& s : syms) std::cout << "    [ NM ] " << s << "\n";
    BEZEL_EXPECT_EQ(syms.size(), 2u);
}
