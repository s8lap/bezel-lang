//! case: s27_5_8901
//! doc: spec
//! section: 27.5
//! title: a slot store into a captured [2]string? local inside a lambda is
//!   visible after the call
//! rule: Modifications to a captured variable inside the lambda are visible
//!   outside, and vice versa.
//! cites: 27.5, 15.1
//! expect: run
//! output: n=1380
//! issue: 10189
//! notes: Harvested from the rev-elemown-3 review (corpus-candidates,
//!   lam_slotstore_inside). Control for #10189's [N]string? element
//!   ownership family (a clean base-and-tip run): the printed sum reads the
//!   slot's string after the copy or store, so a lost store or a
//!   prematurely freed string changes or crashes the output; a leak is not
//!   observable here, the corpus has no leak oracle.
module Conf;
// trace: v is captured by the lambda, which stores s in v[0]; the quoted rule makes the modification visible outside, so after f() v[0] = "s{k}" and the read adds its length (without the rule it would add 0). s.Length adds the same length. Over k = 0..199 the string "s{k}" has length 2 for k < 10, 3 for 10 <= k < 100 and 4 for 100 <= k < 200, so the sum of lengths is 10*2 + 90*3 + 100*4 = 690. Each iteration adds this length twice (two reads of the same string), so n = 2 * 690 = 1380.

public class Program
  public static method Main()
    var n := 0;
    for var k in 0..<200 do
      var v: [2]string? := [null, null];
      var s := $"s{k}";
      var f := lambda() => do v[0] := s; end;
      f();
      n := n + (v[0]?.Length ?? 0) + s.Length;
    end;
    Console.WriteLine($"n={n}");
  end Main;
end Program;
