//! case: s28_9_9962
//! doc: spec
//! section: 28.9
//! title: a function value copied out of a for-in over a temporary array outlives that array
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9, 28.11, 28.3
//! expect: run
//! stdout: 400
//! notes: Harvested from the #9590 review (r43-rev-m238-9590, d1_forin_store_outer). `Mk()` returns a fresh
//!   array with one function value; the for-in copies that value into the outer array `keep`, and the
//!   temporary array is disposed when the loop's full expression ends (K8). The runtime keeps the function
//!   value alive for the copy (28.9), so calling every kept element afterwards is valid: 200 elements, each
//!   `x + 1` at 1 = 2; 400.
module Conf;

public class Program
  public static method Mk(): owned Array<(int) -> int>
    var arr: Array<(int) -> int> := [];
    var g := lambda(x: int) => x + 1;
    arr.Add(g);
    return arr;
  end Mk;

  public static method Main()
    var t := 0;
    var keep: Array<(int) -> int> := [];
    for var i in 0 ..< 200 do
      for var g in Program.Mk() do
        keep.Add(g);
      end for;
    end for;
    for var f in keep do t := t + f(1); end for;
    Console.WriteLine(t);
  end Main;
end Program;
