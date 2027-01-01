//! case: s28_9_9960
//! doc: spec
//! section: 28.9
//! title: a function value stored in a discarded temporary array stays valid in the local it came from
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry no disposal obligation
//! cites: 28.9, 28.3, 28.11
//! expect: run
//! stdout: 40800
//! notes: Harvested from the #9590 review (r43-rev-m238-9590, e2_also_local_after). `new Array<(int) -> int>(1, g)`
//!   is a fresh array holding `g`; the unbound array temporary dies at the end of each full expression (K8), and
//!   function values carry no disposal obligation (28.9), so the local `g` is untouched and still callable
//!   after each temporary. Trace per iteration with k = i: Count 1; g(1) = 1 + i; Count 1; g(2) = 2 + i;
//!   5 + 2i. Sum over i in 0..199 = 5*200 + 2*19900 = 40800.
//!   Corrected for #5518: the array was made by `MkWith(g: (int) -> int)`, which stored its plain parameter, and a
//!   plain function-typed parameter may not be "stored into any collection, a local one included" (§40.1, v0.388).
//!   `g` itself captures an `int`, which contributes no source (§39.1, *Provenance* clause 1).
module Conf;

public class Program
  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      var k := i;
      var g := lambda(x: int) => x + k;
      t := t + new Array<(int) -> int>(1, g).Count;
      t := t + g(1);
      t := t + new Array<(int) -> int>(1, g).Count;
      t := t + g(2);
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
