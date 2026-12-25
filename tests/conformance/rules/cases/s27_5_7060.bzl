//! case: s27_5_7060
//! doc: spec
//! section: 27.5
//! title: a setter passes `value` by ref beside a lambda that captured it, in one call
//! rule: Modifications to a captured variable inside the lambda are visible outside,
//!   and vice versa
//!   A captured variable therefore has one source set at every read, inside or
//!   outside the lambda: the union over every assignment to it in any of those
//!   bodies (§27.5) ... A `ref` argument naming a mutable local or writable
//!   field is a true alias: callee writes are visible through the caller's
//!   location immediately (§22.3)
//! cites: 27.5, 22.3, 23.3
//! expect: run
//! output: 5200
//! issue: 2719
//! notes: Harvested from the #9543 review's corpus-candidates
//!   (s23_3_value_by_ref_beside_its_capture). The `ref` argument is passed
//!   beside the capturing lambda in one call: the write through the alias is a
//!   modification of the captured variable, so the lambda reads the written
//!   value and the sum over the loop is 5200. The compiler aborts with an
//!   invalid free on this program (recorded divergence, issue 2719).
module Conf;
import System;
public class K
  public property S: string := "";
  public property N: int := 0;
  public property V: string
   get => S;
   set => do
    var n := Program.Add(ref value, lambda(): int => value.Length);
    S := value;
    N := n;
   end;
  end V;
end K;
public class Program
  public static method Add(ref x: string, f: () -> int): int
    var k := f();
    x := x + "a";
    return k * 10 + f();
  end Add;
  public static method Main()
    var a := 0;
    for var i in 0..<200 do
      var k := new K();
      k.V := "a" + (i mod 10).ToString();
      a := a + k.N + k.S.Length;
    end;
    Console.WriteLine(a);
  end Main;
end Program;
