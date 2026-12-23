// fix #11050 (§28.9 / §22.4, v0.368; stdlib §4.8, §4.11, §6.9): the string
// that an inline `out var` receives from a built-in `Try*` call lives as long as
// the variable does, whatever happens to the collection.
//
// THE RULES.
//   §22.4: `out var name` "declares a new variable inline", in scope "from the
//     call onward": a local like any other.
//   §28.9 "Held while referenced": "a runtime-managed value is not reclaimed while
//     any live location refers to it — a local in scope, ... a slot of a
//     collection of either family".
// So the recipient holds a reference of its own beside the collection's.
//
// THE DEFECT. A reading call (`TryGetValue`, `TryPeek`) left the collection's
// reference alone in the recipient's slot: the string was freed when the
// collection dropped it. A pre-declared recipient was right.
//
// The rows of `expectOwned` run 200 iterations under AddressSanitizer and
// LeakSanitizer and check the sum of the lengths read, so a string freed early, a
// string released twice and a string never released each turn them red.
//
// A record takes no reference of its own to a string stored in it (#8484). The
// recipient's reference is then not given back, a leak as for a declared local,
// and the rows of `expectReadable` allow it.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

JitResult runMembers(const std::string& members) {
    return runAotChecked(R"BZL(
module M;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public record Rec(S: string, N: int);
public class Holder
  public Size: int := 0;
  public Fn: (() -> int)? := null;
  private _i: int;
  public constructor(i: int)
    _i := i;
    using var s := new Stack<string>();
    s.Push($"key{i}");
    if s.TryPeek(out var r) then s.Clear(); Size := r.Length; end;
  end constructor;
  destructor
    using var s := new Stack<string>();
    s.Push($"key{_i}");
    if s.TryPeek(out var r) then s.Clear(); Program.Sink(r.Length); end;
  end destructor;
end Holder;
public class Program
  private static _sum: int := 0;
  public static method Sink(n: int) _sum := _sum + n; end Sink;
)BZL" + members + R"BZL(
  public static method Main(): int
    for var i in 100 ..< 300 do Work(i); end;
    Console.WriteLine(_sum);
    return 0;
  end Main;
end Program;
)BZL");
}

void expectOwned(const std::string& members, const std::string& expected) {
    JitResult r = runMembers(members);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
}

// The program printed `expected` and neither AddressSanitizer nor the
// over-release check fired. The harness appends LeakSanitizer's report to the
// output, so `expected` is a prefix of it.
void expectReadable(const std::string& members, const std::string& expected) {
    JitResult r = runMembers(members);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_EQ(r.stdoutText.substr(0, expected.size()), expected);
    for (const auto& d : r.diagnostics.diagnostics()) {
        BEZEL_EXPECT_TRUE(d.message.find("ERROR: AddressSanitizer") ==
                          std::string::npos);
        BEZEL_EXPECT_TRUE(d.message.find("over-release") == std::string::npos);
    }
}

}  // namespace

// stdlib §4.8, the issue's program: the table gives its reference back when
// the value is overwritten, and the recipient still reads it.
BEZEL_TEST(codegen_out_var_string_recipient_11050, dictionary_overwritten_after_trygetvalue) {
    expectOwned(R"BZL(
  static method Work(i: int)
    using var d := new Dictionary<string, string>();
    d["a"] := $"key{i}";
    _ := d.TryGetValue("a", out var r);
    d["a"] := $"other{i}";
    Sink((r ?? "none").Length);
  end Work;
)BZL", "1200\n");
}

// stdlib §4.8, §4.11: the four calls that read and leave the element in
// place, each followed by another way for the collection to drop it.
BEZEL_TEST(codegen_out_var_string_recipient_11050, every_reading_member_after_the_collection_drops_the_string) {
    expectOwned(R"BZL(
  static method Work(i: int)
    using var d := new Dictionary<int, string?>();
    d[1] := $"key{i}";
    if d.TryGetValue(1, out var a) then d.Remove(1); Sink(a!.Length); end;
    using var o := new SortedDictionary<string, string>();
    o["a"] := $"key{i}";
    if o.TryGetValue("a", out var b) then o.Clear(); Sink(b.Length); end;
    using var s := new Stack<string>();
    s.Push($"key{i}");
    if s.TryPeek(out var c) then s.Clear(); Sink(c.Length); end;
    var q := new Queue<string>();
    q.Enqueue($"key{i}");
    if q.TryPeek(out var e) then q.Dispose(); Sink(e.Length); end;
  end Work;
)BZL", "4800\n");
}

// §28.3, §17.8: a plain parameter borrows for the call, and `r!` is `r`; the
// recipient still gives its own reference back.
BEZEL_TEST(codegen_out_var_string_recipient_11050, recipient_passed_on) {
    expectOwned(R"BZL(
  static method Len(s: string): int return s.Length; end Len;
  static method Work(i: int)
    using var d := new Dictionary<string, string>();
    d["a"] := $"key{i}";
    if d.TryGetValue("a", out var r) then Sink(Len(r!)); d.Clear(); Sink(Len(r!)); end;
  end Work;
)BZL", "2400\n");
}

// §28.9: a record that outlives the collection still names a live string.
BEZEL_TEST(codegen_out_var_string_recipient_11050, record_component_outlives_the_collection) {
    expectReadable(R"BZL(
  static method Get(i: int): Rec
    using var d := new Dictionary<string, string>();
    d["a"] := $"key{i}";
    if d.TryGetValue("a", out var r) then d.Clear(); return new Rec(r!, i); end;
    return new Rec("", 0);
  end Get;
  static method Work(i: int) var x := Get(i); Sink(x.S.Length); end Work;
)BZL", "1200\n");
}

// BOUNDARY CONTROL (green on the base): the record names a string that the
// program wrote to the recipient, which the collection never held. Red when the
// recipient of a reading call is released without the escape walk.
BEZEL_TEST(codegen_out_var_string_recipient_11050, control_rewritten_recipient_in_a_record) {
    expectReadable(R"BZL(
  static method Get(i: int): Rec
    using var d := new Dictionary<string, string>();
    d["a"] := "stored";
    if d.TryGetValue("a", out var r) then r := r! + i.ToString(); return new Rec(r!, i); end;
    return new Rec("", 0);
  end Get;
  static method Work(i: int) var x := Get(i); Sink(x.S.Length); end Work;
)BZL", "1800\n");
}

// BOUNDARY CONTROL (green on the base): a lambda reads the recipient of a method
// of the program, and a record names its string. Red when the capture cell takes
// the string over without the escape walk.
BEZEL_TEST(codegen_out_var_string_recipient_11050, control_captured_recipient_in_a_record) {
    expectReadable(R"BZL(
  static method Name(i: int, out n: string?): bool n := $"key{i}"; return true; end Name;
  static method Get(i: int): Rec
    if Name(i, out var r) then
      var size := lambda(): int => r!.Length;
      return new Rec(r!, size());
    end;
    return new Rec("", 0);
  end Get;
  static method Work(i: int) var x := Get(i); Sink(x.S.Length); end Work;
)BZL", "1200\n");
}

// §28.9: the return hands the caller a reference of its own; the paths that do
// not return give the recipient's back.
BEZEL_TEST(codegen_out_var_string_recipient_11050, returned_recipient_outlives_the_collection) {
    expectOwned(R"BZL(
  static method Find(i: int): string
    using var d := new Dictionary<string, string>();
    d["a"] := $"key{i}";
    if d.TryGetValue("a", out var r) then
      d.Clear();
      if i mod 2 = 0 then return r; end;
      Sink(r.Length);
    end;
    return "";
  end Find;
  static method Work(i: int) Sink(Find(i).Length); end Work;
)BZL", "1200\n");
}

// The same rule for a recipient that a method of the program fills.
BEZEL_TEST(codegen_out_var_string_recipient_11050, returned_recipient_of_a_user_method) {
    expectOwned(R"BZL(
  static method Name(i: int, out n: string): bool n := $"key{i}"; return true; end Name;
  static method Find(i: int): string
    if Name(i, out var r) then return r; end;
    return "";
  end Find;
  static method Work(i: int) Sink(Find(i).Length); end Work;
)BZL", "1200\n");
}

// §22.4: a `while` condition is evaluated again inside the recipient's scope.
BEZEL_TEST(codegen_out_var_string_recipient_11050, while_condition_gives_back_what_it_left) {
    expectOwned(R"BZL(
  static method Work(i: int)
    using var d := new Dictionary<string, string>();
    d["a"] := $"key{i}";
    var k := 0;
    while k < 3 and d.TryGetValue("a", out var r) do
      k := k + 1;
      d["a"] := $"key{i + k}";
      Sink(r.Length);
    end;
    using var s := new Stack<string>();
    s.Push($"key{i}"); s.Push($"key{i}");
    while s.TryPop(out var p) do Sink(p.Length); end;
  end Work;
)BZL", "6000\n");
}

// stdlib §6.9: `TryReceive` moves the channel's reference into the recipient.
BEZEL_TEST(codegen_out_var_string_recipient_11050, channel_receive_loop) {
    expectOwned(R"BZL(
  static method Work(i: int)
    var ch := new Channel<string>(4);
    var snd := ch.NewSender();
    snd.Send($"key{i}"); snd.Send($"key{i}");
    while ch.TryReceive(out var r) do Sink(r.Length); end;
    snd.Dispose();
    ch.Dispose();
  end Work;
)BZL", "2400\n");
}

// §28.9: the assignment gives back the string that it displaces.
BEZEL_TEST(codegen_out_var_string_recipient_11050, assigned_recipient) {
    expectOwned(R"BZL(
  static method Work(i: int)
    using var d := new Dictionary<string, string>();
    d["a"] := $"key{i}";
    if d.TryGetValue("a", out var r) then
      r := $"new{i}";
      d.Clear();
      r := r + "x";
      Sink(r.Length);
    end;
  end Work;
)BZL", "1400\n");
}

// §27.5: one lambda reads the recipient after the collection dropped the
// string, one writes it.
BEZEL_TEST(codegen_out_var_string_recipient_11050, captured_recipient) {
    expectOwned(R"BZL(
  static method Work(i: int)
    using var d := new Dictionary<string, string>();
    d["a"] := $"key{i}";
    if d.TryGetValue("a", out var r) then
      var size := lambda(): int => r!.Length;
      d.Clear();
      Sink(size());
    end;
    using var s := new Stack<string>();
    s.Push($"key{i}");
    if s.TryPop(out var p) then
      var set := lambda() => do p := $"new{i}"; end;
      set();
      Sink(p!.Length);
    end;
  end Work;
)BZL", "2400\n");
}

// §27.5, §22.4: every pass declares a fresh recipient, and the closure that
// outlives the pass holds that pass's string.
BEZEL_TEST(codegen_out_var_string_recipient_11050, recipient_captured_in_a_loop) {
    expectOwned(R"BZL(
  static method Work(i: int)
    using var h := new Holder(i);
    using var d := new Dictionary<string, string>();
    d["a"] := $"key{i}";
    for var z in 0 ..< 3 do
      if d.TryGetValue("a", out var r) then h.Fn := lambda(): int => r!.Length; end;
      d["a"] := $"other{i + z}";
    end;
    d.Clear();
    Sink(h.Fn!());
  end Work;
)BZL", "2800\n");
}

// §27.5: a loop inside the recipient's scope makes several closures over the one
// variable. Its reference is not given back then (a leak, as before #11050).
BEZEL_TEST(codegen_out_var_string_recipient_11050, recipient_captured_in_an_inner_loop) {
    expectReadable(R"BZL(
  static method Work(i: int)
    using var h := new Holder(i);
    using var d := new Dictionary<string, string>();
    d["a"] := $"key{i}";
    for var y in 0 ..< 2 do
      if d.TryGetValue("a", out var r) then
        for var z in 0 ..< 2 do h.Fn := lambda(): int => r!.Length; end;
      end;
      d["a"] := $"other{i + y}";
    end;
    d.Clear();
    Sink(h.Fn!());
  end Work;
)BZL", "2800\n");
}

// §30: the recipient keeps its reference across the `await`, and gives it back
// on both ways out.
BEZEL_TEST(codegen_out_var_string_recipient_11050, async_body) {
    expectOwned(R"BZL(
  static async method Find(i: int): Task<string>
    using var d := new Dictionary<string, string>();
    d["a"] := $"key{i}";
    if d.TryGetValue("a", out var r) then
      d.Clear();
      await Task.Delay(0);
      if i mod 2 = 0 then return r; end;
      Sink(r.Length);
    end;
    return "";
  end Find;
  static async method Go(i: int): Task
    var s := await Find(i);
    Sink(s.Length);
  end Go;
  static method Work(i: int) Go(i).Wait(); end Work;
)BZL", "1200\n");
}

// §29.3: the recipient is a local of the iterator, released at its scope end or
// when the enumeration is abandoned.
BEZEL_TEST(codegen_out_var_string_recipient_11050, iterator_body_run_to_its_end_and_abandoned) {
    expectOwned(R"BZL(
  static method Sizes(i: int): IEnumerable<int>
    using var s := new Stack<string>();
    s.Push($"key{i}");
    if s.TryPeek(out var r) then
      s.Clear();
      yield return 1;
      yield return r.Length;
    end;
  end Sizes;
  static method Work(i: int)
    for var n in Sizes(i) do Sink(n); end;
    for var n in Sizes(i) do Sink(n); break; end;
  end Work;
)BZL", "1600\n");
}

// The other bodies that a recipient can stand in.
BEZEL_TEST(codegen_out_var_string_recipient_11050, constructor_destructor_and_lambda_bodies) {
    expectOwned(R"BZL(
  static method Work(i: int)
    using var h := new Holder(i);
    Sink(h.Size);
    var f := lambda(n: int): int => do
      using var s := new Stack<string>();
      s.Push($"key{n}");
      if s.TryPeek(out var r) then s.Clear(); return r.Length; end;
      return 0;
    end;
    Sink(f(i));
  end Work;
)BZL", "3600\n");
}
