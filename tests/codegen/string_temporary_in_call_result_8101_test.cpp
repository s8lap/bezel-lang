// fix #8101 / #11507 (§9.7, §37.8, v0.377): a string temporary
// that a call's record result holds.
//
// `Wrap(s: string): R => new R(s, 1)` keeps its argument in the result without
// a reference of its own. `Wrap(a + b).S` released the temporary `a + b` right
// after the call, so the read met freed memory. The same happened when the
// result was passed on, came from an override, an interface method, a
// forwarding factory or an operator's body, or was returned. §37.8 (*Held while
// referenced*): the string is not reclaimed while a live location refers to it.
//
// Every row runs under the generated-code ASan/LSan net 200 times, checks the
// text that it read, and is RED on the base c98b2a64d (heap-use-after-free).

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {

// Compiled, ran, printed `out`, and neither a memory error nor a leak.
void cleanWithOutput(const char* program, const std::string& out) {
    const auto r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// The program of issue #8101.
BEZEL_TEST(string_temporary_in_call_result_8101,
           inline_read_of_the_result_spec_37_8) {
    cleanWithOutput(
        "module M; "
        "import System; "
        "public record Named(Tag: string, N: int); "
        "public class Make "
        "public static method Str(n: int): string => \"s\" + n.ToString(); "
        "public static method Wrap(s: string): Named => new Named(s, 1); "
        "end Make; "
        "public class Program "
        "public static method Main(): int "
        "var t := 0; "
        "for var i in 0..199 do "
        "t := t + Make.Wrap(Make.Str(i)).Tag.Length; "
        "end; "
        "Console.WriteLine($\"{t}\"); "
        "return 0; "
        "end Main; "
        "end Program; ",
        "690\n");
}

// Seven uses of one shape; each is a heap-use-after-free by itself on the base,
// except the bound local of a direct factory, which is not here.
BEZEL_TEST(string_temporary_in_call_result_8101,
           passed_dispatched_forwarded_returned_spec_9_7) {
    cleanWithOutput(
        "module M; "
        "import System; "
        "public record R(S: string, N: int); "
        "public interface IMaker "
        "method Of(s: string): R; "
        "end IMaker; "
        "public class Base: IMaker "
        "public virtual method Of(s: string): R => new R(\"base\", 0); "
        "end Base; "
        "public class Derived: Base "
        "public override method Of(s: string): R => new R(s, 1); "
        "end Derived; "
        "public class Program "
        "static method Wrap(s: string): R => new R(s, 1); "
        "static method Forward(s: string): R => Wrap(s); "
        "static method Same(r: R, e: string): bool => r.S = e; "
        "static method Returned(i: int): R "
        "return Wrap($\"value{i}\" + \"!\"); "
        "end Returned; "
        "static method Junk(i: int): int => $\"junk{i}\".Length; "
        "static method Run(i: int, m: IMaker, b: Base): int "
        "var s := $\"value{i}\"; "
        "var e := s + \"!\"; "
        "var ok := 0; "
        "if Wrap(s + \"!\").S = e then ok := ok + 1; end if; "
        "if Same(Wrap(s + \"!\"), e) then ok := ok + 1; end if; "
        "if $\"{Wrap(s + \"!\").S}\" = e then ok := ok + 1; end if; "
        "var fromInterface := m.Of(s + \"!\"); "
        "var fromVirtual := b.Of(s + \"!\"); "
        "var forwarded := Forward(s + \"!\"); "
        "var returned := Returned(i); "
        "ok := ok + Junk(i) - Junk(i); "
        "if fromInterface.S = e then ok := ok + 1; end if; "
        "if fromVirtual.S = e then ok := ok + 1; end if; "
        "if forwarded.S = e then ok := ok + 1; end if; "
        "if returned.S = e then ok := ok + 1; end if; "
        "return ok; "
        "end Run; "
        "public static method Main(): int "
        "using var d := new Derived(); "
        "var t := 0; "
        "for var i in 0..<200 do t := t + Run(i, d, d); end for; "
        "Console.WriteLine($\"{t}\"); "
        "return 0; "
        "end Main; "
        "end Program; ",
        "1400\n");
}

// The program of issue #11507: the factory call is an operator's body.
BEZEL_TEST(string_temporary_in_call_result_8101,
           operator_body_calls_the_factory_spec_25) {
    cleanWithOutput(
        "module M; "
        "import System; "
        "public record Tag(S: string) "
        "public static method operator +(a: Tag, b: Tag): Tag => Tag.Make(a.S + b.S); "
        "public static method Make(s: string): Tag => new Tag(s); "
        "end Tag; "
        "public class Program "
        "static method Run(i: int): int "
        "var x := new Tag(\"x\"); "
        "var u := x + new Tag(\"yy\"); "
        "return u.S.Length; "
        "end Run; "
        "public static method Main(): int "
        "var t := 0; "
        "for var i in 0..<200 do t := t + Program.Run(i); end for; "
        "Console.WriteLine($\"{t}\"); "
        "return 0; "
        "end Main; "
        "end Program; ",
        "600\n");
}

// The other side: `h.Get()` gives a string that `h` keeps alive. The caller
// still releases its own reference, also when the record's string is read and
// stored. Green on the base; red (a leak) if the caller's reference always
// passes to the result.
BEZEL_TEST(string_temporary_in_call_result_8101,
           string_held_by_somebody_else_is_released_spec_37_8) {
    cleanWithOutput(
        "module M; "
        "import System; "
        "public record R(S: string, N: int); "
        "public class H(f: string) "
        "public F: string := f; "
        "public method Get(): string => this.F; "
        "end H; "
        "public class Program "
        "static method Wrap(s: string): R => new R(s, 1); "
        "public static method Main(): int "
        "var t := 0; "
        "for var i in 0..<200 do "
        "using var h := new H($\"value{i}\" + \"!\"); "
        "var s := Wrap(h.Get()).S; "
        "t := t + s.Length + h.F.Length; "
        "end for; "
        "Console.WriteLine($\"{t}\"); "
        "return 0; "
        "end Main; "
        "end Program; ",
        "3380\n");
}
