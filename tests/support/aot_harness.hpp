#pragma once

// The parts of the AOT harness (aot_support.cpp) that the harness's own
// self-tests and the shard summary in test_main.cpp reach into. An ordinary
// test includes support/aot_support.hpp instead. Each function is documented at
// its definition.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "support/CodegenOptions.hpp"
#include "support/force_sanitize.hpp"    // LeakDetectMode
#include "support/jit_result.hpp"

namespace bezel::test::aot_detail {

// ── Running a compiled program: deadlines, capture, the scratch directory.
int aotTimeoutSec();

// Default cap on captured-output reads: 256 KiB, matching runJit's readStderr
// (codegen_support.hpp). qr1 M2: a runaway program that prints unbounded to
// stdout must NOT be pulled wholesale into RAM and OOM the shard under the
// 8-12G dev_heavy cage.
inline constexpr std::size_t kSlurpCap = 1u << 18;  // 256 KiB

std::string slurp(const std::string& path, std::size_t cap = kSlurpCap);
int spawnCaptured(const std::vector<std::string>& argv,
                  const std::string& outPath, const std::string& errPath,
                  int timeoutSec, bool& timedOut,
                  const std::vector<std::pair<std::string, std::string>>&
                      extraEnv = {},
                  int* execErrno = nullptr);
std::string makeWorkDir(std::string* why);
std::string makeWorkDir();

// RAII cleanup of a work dir (kept when BEZEL_AOT_KEEP is set, for debugging).
struct WorkDir {
    std::string path;
    ~WorkDir();
};

JitResult runProgramFill(JitResult& r, const std::string& exePath,
                         const std::string& outPath,
                         const std::string& errPath,
                         const codegen::CodegenOptions& opts,
                         LeakDetectMode leakMode, const char* who,
                         const std::string& asanOptionsOverride = {});

// ── Infrastructure failures (#3007) and timeouts (#3732). Both fail the current
// test and are tallied; InfraExpectation intercepts the first, for its self-test.
std::atomic<std::uint64_t>& infraFailureCount();

struct InfraExpectation;
InfraExpectation*& currentInfraExpectation();

struct InfraExpectation {
    InfraExpectation() : prev_(currentInfraExpectation()) {
        currentInfraExpectation() = this;
    }
    ~InfraExpectation() {
        currentInfraExpectation() = prev_;
        // Undo this scope's contribution to the process tally: a deliberate
        // probe is not a real outage, and the `INFRA:` line must stay true.
        if (count)
            infraFailureCount().fetch_sub(count, std::memory_order_relaxed);
    }
    InfraExpectation(const InfraExpectation&) = delete;
    InfraExpectation& operator=(const InfraExpectation&) = delete;

    std::uint64_t count = 0;
    std::string lastReason;
    std::string lastWhere;

private:
    InfraExpectation* prev_;
};

void noteInfraFailure(const char* where, const std::string& reason);
JitResult& markInfra(JitResult& r, const char* where,
                     const std::string& reason);
std::atomic<std::uint64_t>& timeoutFailureCount();
void noteTimeoutFailure(const char* where, const std::string& reason);
JitResult& markTimeout(JitResult& r, const char* where,
                       const std::string& reason);
bool writeSource(const std::string& srcPath, std::string_view source,
                 std::string* why);
bool writeSource(const std::string& srcPath, std::string_view source);

// ── The leak oracle (#4638). LeakExpectation intercepts it, for its self-test.
bool hasLeakOnlyReport(const std::string& text);

struct LeakExpectation;
LeakExpectation*& currentLeakExpectation();

// Scoped interception, FOR THE HARNESS'S OWN SELF-TEST ONLY — the exact shape
// of `InfraExpectation` above, and subject to the same ⚠ warning: it is a
// process-global bypass of the strict-mode trip, so one that outlives its test
// body disarms the oracle for the rest of the shard. Non-copyable, and the
// destructor restores the PREVIOUS pointer rather than clearing to null, so
// nesting cannot strand a stale one. The ONLY sanctioned use is a stack-scoped
// local in tests/support/aot_leak_detection_4638_test.cpp, whose whole job is
// to watch the strict oracle FAIL a row and still report green itself.
struct LeakExpectation {
    LeakExpectation() : prev_(currentLeakExpectation()) {
        currentLeakExpectation() = this;
    }
    ~LeakExpectation() { currentLeakExpectation() = prev_; }
    LeakExpectation(const LeakExpectation&) = delete;
    LeakExpectation& operator=(const LeakExpectation&) = delete;

    std::size_t count = 0;
    bool lastFailing = false;
    unsigned long long lastBytes = 0;
    unsigned long long lastAllocs = 0;

private:
    LeakExpectation* prev_;
};

void noteLeakDetection(const char* where, const std::string& report,
                       bool failing);

// ── Compiling and linking in a forked child.

// ---- forked in-process compile -------------------------------------------
enum class CompileOutcome { Ok, Rejected, Crashed, TimedOut, Infra };

struct CompileStatus {
    CompileOutcome outcome = CompileOutcome::Infra;
    std::string diag;   // captured driver stderr (bounded) or an infra message
    int signal = 0;     // valid when outcome == Crashed
};

std::atomic<std::uint64_t>& forkFailureCount();
bool useSelfContainedLink(const codegen::CodegenOptions& opts);
CompileStatus forkedCompile(const std::string& srcPath,
                            const std::string& exePath,
                            const codegen::CodegenOptions& opts,
                            const std::string& ccErrPath);
CompileStatus forkedCompileObject(const std::string& srcPath,
                                  const std::string& objectPath,
                                  const codegen::CodegenOptions& opts,
                                  const std::string& ccErrPath);
CompileStatus forkedLinkVia(bool direct, const std::string& objectPath,
                            const std::string& exePath,
                            const codegen::CodegenOptions& opts,
                            const std::string& ccErrPath);
CompileStatus forkedLink(const std::string& objectPath,
                         const std::string& exePath,
                         const codegen::CodegenOptions& opts,
                         const std::string& ccErrPath);

// ── The direct ld.lld link (#10517) ────────────────────────────────────────
// The harness's split path (cachedCompile -> forkedLink) links by running the
// linker clang WOULD run, directly, instead of through the clang driver. A link
// of a generated program is two process start-ups, not data volume: the driver
// alone is ~23 ms CPU of a ~57 ms link, and `ld.lld` with the same arguments is
// ~30 ms (measured, r45-c-prof-helpers, 2026-12-09). The shipping link
// (Driver::linkExecutableObject, which bezelc and the un-split harness path run)
// is NOT changed, and neither is the sanitizer link (-fsanitize adds the ASan
// runtime and its own flags through the driver) nor the self-contained link
// (which already runs ld.lld directly, #6654).
//
// THE RECIPE is derived, not hand-written: Driver::linkCommandLine is run
// through `clang -###` ONCE per process (in the PARENT, before any fork) and the
// linker line it prints is kept as an argv with two slots for the per-link
// object and executable paths. So a flag edited in linkCommandLine still reaches
// the direct link, and the expansion's distro-specific parts (the gcc version
// directory, crt1.o/crti.o/crtbegin.o, the -L search path, -lgcc/-lc) are
// whatever this machine's clang would have used.
//
// THE KEY: the expanded argv is the K2 recipe (directLinkRecipeSignature), so a
// machine whose expansion differs (another gcc directory, a new crt) never
// shares link products with this one, and a direct product never aliases a
// clang-driver one ("direct;" tag).
//
// FALLBACK: if the derivation fails or the line has an unknown shape (not
// ld.lld, no crt1.o/crti.o, no `-o` exe slot, ...), the harness keeps linking
// through the clang driver and says why ONCE on stderr. Never silent.
// BEZEL_AOT_DIRECT_LINK=0 forces that same fallback (A/B timing, bisecting).
struct DirectLinkRecipe {
    bool usable = false;
    std::string why;                 // why it is not usable
    std::vector<std::string> argv;   // argv[0] = the linker; slots below
    std::string runtimeLib;          // the runtime archive path inside argv ("" = none)
    std::string linkerVersion;       // `ld.lld --version`: part of the key (the
                                     // toolchain identity hashes `ld`, not lld)
};

// The object slot is /dev/null: clang drops a NONEXISTENT input from the linker
// line (and exits 1), but keeps an existing one, so the slot must be a real file.
inline constexpr const char* kDirectObjSlot = "/dev/null";

inline constexpr const char* kDirectExeSlot = "bezel-direct-link-EXE-slot";
DirectLinkRecipe deriveDirectLinkRecipe(std::string_view dashOutput,
                                        const std::string& runtimeLib);
std::string directLinkRecipeSignatureFor(const DirectLinkRecipe& r);
std::vector<std::string> directLinkArgv(const DirectLinkRecipe& r,
                                        const std::string& objectPath,
                                        const std::string& exePath);
const DirectLinkRecipe& directLinkRecipe();
const std::string& directLinkRecipeSignature();
bool directLinkChosen(const DirectLinkRecipe& r, bool disabled,
                      bool sanitizeAddress, bool selfContained);
bool useDirectLink(const codegen::CodegenOptions& opts);

// ── The identity of this build, which every cache key contains.
bool sha256File(const std::string& path, std::array<uint8_t, 32>& out);
std::string toHex(const std::array<uint8_t, 32>& d);
bool toolchainIdentityFrom(std::string_view clangVer,
                           std::string_view ldVer,
                           std::string_view llvmInfo,
                           std::array<uint8_t, 32>& out);
bool manifestDeclaresExe(std::string_view manifestText,
                         const std::string& exePath);
std::string testBinaryManifestPath();
bool runningExeIsADeclaredTestBinary();
std::string linkTimeCoreDigestPath();
bool parseHexDigest(std::string_view text,
                    std::array<uint8_t, 32>& out);
bool readLinkTimeCoreDigest(const std::string& path,
                            std::array<uint8_t, 32>& out);
bool archiveIdentityIsTrusted(bool haveLinkTimeRecord,
                              const std::array<uint8_t, 32>& recorded,
                              const std::array<uint8_t, 32>& coreHash,
                              bool mtimeOrderingOk);

// The per-process build identity, computed ONCE (hashing the ~100 MB core
// archive or the test binary is a few hundred ms; amortized over the whole
// shard it is negligible).
//
// `compiler` and `runtime` are kept SEPARATE — that separation is what lets the
// two-level cache key each build half on its own inputs (see the "k3" comment
// below). `combined` folds compiler ‖ runtime ‖ toolchain into the KE identity.
// (Pre-#3006 `combined` was SHA-256(compiler ‖ runtime) only — the k2 identity.
// Folding in toolchain deliberately shifts EVERY exe key: entries stored before
// the toolchain was tracked were built under an UNTRACKED external clang/ld/
// libLLVM, so they cannot be proven sound against the current toolchain and are
// orphaned — never hit — rather than risked. The schema tag stays "k2;": a
// different hash (toolchain now in the input) is a different key with no
// collision, so no tag bump is needed; the orphans fall to the size GC.)
struct BuildIdentity {
    bool usable = false;        // false => no sound identity; cache disabled
    bool splitUsable = false;   // false => the two-level (k3) path is unsound here
    std::array<uint8_t, 32> compiler{};   // core.a (guarded) or /proc/self/exe
    std::array<uint8_t, 32> runtime{};    // libbezel_runtime.a; valid iff splitUsable
    std::array<uint8_t, 32> toolchain{};  // per #3006: clang/ld/libLLVM; required
    std::array<uint8_t, 32> bezelc{};     // per #4908: the bezelc driver binary
    std::array<uint8_t, 32> combined{};   // SHA-256(compiler ‖ runtime ‖ toolchain ‖ bezelc)
};

const BuildIdentity& buildIdentity();
const std::array<uint8_t, 32>* combinedIdentity();

// ── The cache keys.
const std::string& cacheKeyEnvironment();
std::string withEnvironment(std::string mode, std::string_view envText);
std::string linkModeKeyText(const codegen::CodegenOptions& opts);
std::string withLinkMode(std::string mode, std::string_view linkText);
std::string modeString(const codegen::CodegenOptions& opts);
std::string bundleIdentityFrom(const std::string& dir);
std::string selfContainedRecipeSignatureFor(std::string_view bundleId);
std::string computeCacheKey(std::string_view source,
                            const codegen::CodegenOptions& opts);
std::string codegenModeString(const codegen::CodegenOptions& opts);
const std::string& linkRecipeSignature(bool sanitizeAddress);
std::string composeObjectKey(const std::array<uint8_t, 32>& compilerId,
                             const std::array<uint8_t, 32>& runtimeId,
                             const std::string& codegenMode,
                             std::string_view preludeText,
                             std::string_view source,
                             const std::array<uint8_t, 32>& toolchainId);
const std::string& preludeFingerprint();
std::string composeLinkKey(const std::array<uint8_t, 32>& objectHash,
                           const std::array<uint8_t, 32>& runtimeId,
                           const std::string& recipe,
                           const std::array<uint8_t, 32>& toolchainId);
std::string computeObjectKey(std::string_view source,
                             const codegen::CodegenOptions& opts);
std::string computeLinkKey(const std::array<uint8_t, 32>& objectHash,
                           const codegen::CodegenOptions& opts);

// ── The cache store and its statistics.
bool cacheEnabled();

// Per-process hit/miss counters (a hit is served from the cache; a miss ran the
// real compiler — including reject/crash/timeout, which are never cacheable).
struct CacheStats {
    std::atomic<std::uint64_t> hits{0};      // executable served (KE or K2)
    std::atomic<std::uint64_t> misses{0};    // the real linker ran
    std::atomic<std::uint64_t> exeKeyHits{0};  // KE: whole build skipped
    std::atomic<std::uint64_t> objHits{0};     // K1: front-end skipped
    std::atomic<std::uint64_t> linkHits{0};    // K2: link skipped after a compile
    // per #3014: a silently-failing store is the #3003 defect class (each of 17
    // PIDs stored ~1,700-2,500 entries then failed every store until exit, with
    // NO telemetry of it). Counting failures + the last errno makes that class
    // visible in the stats sink. storeFsyncs (#3009) proves the durability fsync
    // actually ran on the install path — the regression test pins the mechanism.
    std::atomic<std::uint64_t> storeFailures{0};
    std::atomic<std::uint64_t> storeFsyncs{0};
    // per #3669: renames that SKIPPED the #3009 durability fsync because
    // BEZEL_AOT_STORE_FSYNC=0 was in force. A no-fsync storeToCache bumps this
    // TWICE (the entry's own rename and its size-sidecar's rename), so it is a
    // "how much durability was traded away" signal, not a store count.
    std::atomic<std::uint64_t> storeFsyncSkipped{0};
    // per #3669: cache entries REJECTED on read because their size sidecar
    // disagreed with the entry's actual size (a torn/short entry). Deliberately
    // NOT called `verify_misses` on the [aot-cache] line: gate.sh:1086 sums the
    // shard log with an UNANCHORED `grep -aoE 'misses=[0-9]+'`, so a field
    // spelled `verify_misses=` would be silently added into the gate's reported
    // AOT miss total. `verify_rejects=` cannot collide with any of the three
    // fields the gate greps (hits= / misses= / store_failures=).
    std::atomic<std::uint64_t> verifyRejects{0};
    std::atomic<int> lastStoreErrno{0};
};

CacheStats& cacheStats();
bool storeFsyncEnabled();
std::error_code durableRename(const std::string& tmp,
                              const std::string& dst,
                              bool doFsync = storeFsyncEnabled());
std::string cacheSidecarPath(const std::string& entry);
std::optional<std::uintmax_t> readSizeSidecar(
    const std::string& sidecarPath);
void emitCacheStatsNow();
bool installFromCache(const std::string& cachePath,
                      const std::string& exePath);
void storeToCache(const std::string& exePath,
                  const std::string& cachePath);

}  // namespace bezel::test::aot_detail
