//! case: s22_3_9930
//! doc: spec
//! section: 22.3
//! title: a string passed by ref is a true alias: the callee's concatenation is visible to the caller
//! rule: A `ref` argument naming a mutable local or writable field is a true alias: callee writes are
//!   visible through the caller's location immediately
//! cites: 22.3, 28.9
//! expect: run
//! stdout: 400
//! notes: Harvested from the #9457 review (r43-rev-c130-9457-ff3, row3_string_typed_ref_slot_control).
//!   The callee's write `s := s + t` is visible through the caller's local, so s is "ab" (length 2)
//!   after each call: 200 * 2 = 400. A string is runtime-managed (28.9), so no disposal obligation
//!   arises. The six function-typed rows of the same candidate set are not taken: each stores a
//!   capturing closure through a ref slot or into an Array slot, which 28.3's function-typed-holder
//!   rule governs and which this harvest could not decide.
module Conf;

public class Program
  public static method Bump(ref s: string, t: string)
    s := s + t;
  end Bump;

  public static method Main(): int
    var n := 0;
    for var i in 0 ..< 200 do
      var s := "a";
      Bump(ref s, "b");
      n := n + s.Length;
    end for;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
