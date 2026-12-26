// fix #11546 — a CHOICE with a unit-typed payload (`Nothing(p: ())`) killed
// `bezelc` with SIGILL and no diagnostic (spec §35.1 *Declaration*, §4.7 *The
// unit type*, §35.7 *Equality, hashing, `ToString`*, §14.1 *Generic
// declarations* — v0.377).
//
// MEASURED on the staging tip f8446fa63 (shared build
// /mnt/fast/shared-builds/f8446fa630fb247561a49fb6e7ec6ea058f38528):
//
//     module M;
//     import System;
//     public choice Q
//       Nothing(p: ()),
//       Some(v: int);
//     end Q;
//     public class Program
//       public static method Main(): int
//         var q: Q := Q.Some(3);
//         var r := 0;
//         case q of
//           Q.Nothing(u) => r := -1,
//           Q.Some(v) => r := v
//         end case;
//         Console.WriteLine($"r={r}");
//         return 0;
//       end Main;
//     end Program;
//
//   bezelc: rc=132 (SIGILL, "Illegal instruction (core dumped)"), stdout
//   empty, stderr empty. §35.1 admits a payload field of ANY type — "each
//   `Identifier ":" Type`" — and §4.7 makes `()` "the type with exactly one
//   value", a legal payload type.
//
// ── ROOT CAUSE: ONE STORAGE POSITION DID NOT ASK FOR THE UNIT PLACEHOLDER ───
//
// §4.7: "`()` is the type with exactly one value". `lowerType` answers LLVM
// `void` for exactly that one type (its `Kind::Unit` arm), and `void` is not
// a legal struct-member type: LLVM's struct-layout walk executes an
// `llvm_unreachable` on one, which in this LLVM build is a hardware trap.
//
// `Emitter::unitStorageTy` is the ONE spelling of "the STORAGE form of a
// lowered type", and the record's positional field, the body field, the
// auto-property and the inline-array element already ask for it (fixes
// #3527 / #2827 / #3528). The CHOICE CASE PAYLOAD did not: `choiceStruct`
// lays a case's payload out as `{ type0, type1, ... }` built by
// `choiceCasePayloadStruct`, which asked `lowerType` directly — so a
// unit-typed payload field was laid out as a `void` MEMBER and the choice
// struct's own layout trapped. The fix routes the payload's field types
// through the same `unitStorageTy`, so a missed position is a missed CALL
// rather than a second spelling.
//
// ── WHY THESE ROWS ───────────────────────────────────────────────────────────
//
// Pre-fix every RED row fails at `r.ran` — no binary was produced, and the
// compiler died with a signal rather than a diagnostic. "It compiles" is
// therefore NOT the oracle: a fix that made the payload zero-width or
// pointer-wide would also stop the trap and would shift or corrupt the
// payload slots around it. Each row reads the NEIGHBOURING payloads back,
// which is where a wrong slot width shows up.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;
using bezel::test::runAotChecked;

// ── T1 — THE MINIMAL REPRO (the issue's own program): the choice with a
// unit-typed payload, constructed and matched. Pre-fix rc=132 with no
// diagnostic; post-fix the program runs and prints the matched value.
BEZEL_TEST(codegen_choice_unit_payload_11546,
           unit_typed_payload_choice_matches_spec_35_1_4_7) {
    auto r = runAot(
        "module M11546A; "
        "import System; "
        "public choice Q "
        "  Nothing(p: ()), "
        "  Some(v: int); "
        "end Q; "
        "public class Program "
        "  public static method Main(): int "
        "    var q: Q := Q.Some(3); "
        "    var r := 0; "
        "    case q of "
        "      Q.Nothing(u) => r := -1, "
        "      Q.Some(v) => r := v "
        "    end case; "
        "    Console.WriteLine($\"r={r}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("r=3\n"));
}

// ── T2 — THE LAYOUT ORACLE. The unit-typed payload sits BESIDE a string
// payload, and the string payload is read back by value, so a zero-width or
// over-wide unit slot that shifted the string slot shows up as text. The
// unit case is matched too, so both payload slots are exercised.
BEZEL_TEST(codegen_choice_unit_payload_11546,
           unit_payload_does_not_disturb_its_neighbours_spec_35_1) {
    auto r = runAot(
        "module M11546B; "
        "import System; "
        "public choice Q "
        "  Nothing(p: ()), "
        "  Text(s: string), "
        "  Some(v: int); "
        "end Q; "
        "public class Program "
        "  public static method Main(): int "
        "    var q: Q := Q.Text(\"hi\"); "
        "    var r := 0; "
        "    case q of "
        "      Q.Nothing(u) => r := -1, "
        "      Q.Text(s) => r := s.Length, "
        "      Q.Some(v) => r := v "
        "    end case; "
        "    Console.WriteLine($\"r={r}\"); "
        "    var q2: Q := Q.Nothing(()); "
        "    case q2 of "
        "      Q.Nothing(u) => r := 7, "
        "      Q.Text(s) => r := 8, "
        "      Q.Some(v) => r := 9 "
        "    end case; "
        "    Console.WriteLine($\"r={r}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("r=2\nr=7\n"));
}

// ── T3 — THE GENERIC INSTANTIATION (§14.1): a generic choice's payload
// layout is per instantiation (§35.13), so a unit-typed payload reaches the
// SAME layout question through a second door — the instantiation `G<()>`,
// whose payload field is the type parameter substituted by the unit type.
BEZEL_TEST(codegen_choice_unit_payload_11546,
           generic_choice_instantiated_at_unit_spec_35_11_35_13_14_1) {
    auto r = runAot(
        "module M11546C; "
        "import System; "
        "public choice G<T> "
        "  A(v: T); "
        "end G; "
        "public class Program "
        "  public static method Main(): int "
        "    var g: G<()> := G<()>.A(()); "
        "    var r := 0; "
        "    case g of "
        "      G.A(v) => r := 1 "
        "    end case; "
        "    Console.WriteLine($\"r={r}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("r=1\n"));
}

// ── T4 — THE MEMORY NET. The same shape under the ASan/LSan oracle
// (`runAotChecked`): the unit-typed payload is a VALUE payload, so the
// choice carries no runtime-managed reference, and a loop that builds and
// matches it many times must neither leak nor trap.
BEZEL_TEST(codegen_choice_unit_payload_11546,
           unit_payload_choice_loop_is_leak_free_spec_35_1_37_8) {
    auto r = runAotChecked(
        "module M11546D; "
        "import System; "
        "public choice Q "
        "  Nothing(p: ()), "
        "  Some(v: int); "
        "end Q; "
        "public class Program "
        "  public static method Main(): int "
        "    var acc := 0; "
        "    var i := 0; "
        "    while i < 200 do "
        "      var q: Q := Q.Some(i); "
        "      case q of "
        "        Q.Nothing(u) => acc := acc - 1, "
        "        Q.Some(v) => acc := acc + v "
        "      end case; "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine($\"acc={acc}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("acc=19900\n"));
}

// ── T5 — BOTH-SIDES CONTROL. T1–T4 all fail at `r.ran` without the fix, so
// nothing in this file would notice a harness break or a syntax slip that
// made every row fail for an unrelated reason. This row is T1 with the
// unit-typed payload replaced by an `int`: the same choice, the same match,
// the same rendering — so it passes on BOTH sides of the fix, and it pins
// that this commit does not change the layout or the matching of an ordinary
// choice.
BEZEL_TEST(codegen_choice_unit_payload_11546,
           control_int_payload_choice_unaffected_spec_35_1) {
    auto r = runAot(
        "module M11546E; "
        "import System; "
        "public choice Q "
        "  Nothing(p: int), "
        "  Some(v: int); "
        "end Q; "
        "public class Program "
        "  public static method Main(): int "
        "    var q: Q := Q.Some(3); "
        "    var r := 0; "
        "    case q of "
        "      Q.Nothing(u) => r := -1, "
        "      Q.Some(v) => r := v "
        "    end case; "
        "    Console.WriteLine($\"r={r}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("r=3\n"));
}
