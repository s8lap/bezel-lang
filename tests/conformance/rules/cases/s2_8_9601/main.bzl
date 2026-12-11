//! case: s2_8_9601
//! doc: spec
//! section: 2.8
//! title: an exported generic body building another module's generic class at its open T runs at
//!   int
//! rule: An external instantiation behaves identically to a same-module instantiation of the same
//!   generic at the same arguments.
//! cites: 2.8.2, 14.1
//! expect: run
//! stdout: 9400
//! notes: Harvested from rev-m99 (cand_10507_a; #10507). Multi-module: LibA a non-generic Box,
//!   LibB a generic Box<T>, Mid an exported generic G<T> whose bodies build both at its own
//!   T. Same-module twin prints the same.
module App;
// trace: Step(i) builds G<int>; SetV(i) builds LibB.Box<int>(i) whose Val() is _n = 42, returns
//   42; Gen(i) builds LibB.Box<int>(i) and LibA.Box(5) and returns w.Val() = 5. Step is 47 for
//   every i, 200 iterations give 200 * 47 = 9400, printed. An external instantiation behaves as
//   the same-module one would.
import Mid;
public class Program
  private static method Step(i: int): int
    using var g := new Mid.G<int>();
    return g.SetV(i) + g.Gen(i);
  end Step;
  public static method Main()
    var n := 0;
    for var i in 0..<200 do n := n + Step(i); end for;
    Console.WriteLine(n);
  end Main;
end Program;
