//! case: s27_5_7059
//! doc: spec
//! section: 27.5
//! title: a setter passes `value` by ref after a kept lambda captured it
//! rule: Modifications to a captured variable inside the lambda are visible outside,
//!   and vice versa
//!   A captured variable therefore has one source set at every read, inside or
//!   outside the lambda: the union over every assignment to it in any of those
//!   bodies (§27.5) ... A `ref` argument naming a mutable local or writable
//!   field is a true alias: callee writes are visible through the caller's
//!   location immediately (§22.3)
//! cites: 27.5, 22.3, 23.3
//! expect: run
//! output: 1200
//! notes: Harvested from the #9543 review's corpus-candidates
//!   (s23_3_value_by_ref_after_a_kept_capture). The setter stores a lambda that
//!   captures `value` and then writes through `value` by a `ref` argument; the
//!   write is a modification of the captured variable, so the stored lambda
//!   reads the written value, and the sum over the loop is 1200.
module Conf;
import System;
public class K
  public property S: string := "";
  public property N: int := 0;
  public property F: () -> int := lambda(): int => 0;
  public property V: string
   get => S;
   set => do
    F := lambda(): int => value.Length;
    var n := Program.Add(ref value);
    S := value;
    N := n;
   end;
  end V;
end K;
public class Program
  public static method Add(ref x: string): int
    x := x + "a";
    return x.Length;
  end Add;
  public static method Main()
    var a := 0;
    for var i in 0..<200 do
      var k := new K();
      k.V := "a" + (i mod 10).ToString();
      a := a + k.F() + k.S.Length;
    end;
    Console.WriteLine(a);
  end Main;
end Program;
