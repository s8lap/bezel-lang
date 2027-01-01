//! case: s28_9_9961
//! doc: spec
//! section: 28.9
//! title: three temporary arrays holding the same function value in one expression leave the local callable
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry no disposal obligation
//! cites: 28.9, 28.3, 28.11
//! expect: run
//! stdout: 20700
//! notes: Harvested from the #9590 review (r43-rev-m238-9590, h4_two_temps_same_cell). Three unbound array
//!   temporaries built from one local function value in one full expression are each disposed at its end
//!   (K8); the function value carries no disposal obligation, so `g(1)` after them still works. Trace per
//!   iteration with g = x + i: Count 1 + Count 1 + (Any true: 1) + g(1) = 1 + i; 4 + i. Sum over i in
//!   0..199 = 4*200 + 19900 = 20700.
//!   Corrected for #5518: each array was made by `MkWith(g: (int) -> int)`, which stored its plain parameter, and a
//!   plain function-typed parameter may not be "stored into any collection, a local one included" (§40.1, v0.388).
//!   `g` itself captures an `int`, which contributes no source (§39.1, *Provenance* clause 1).
module Conf;

public class Program
  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      var g := lambda(x: int) => x + i;
      t := t + new Array<(int) -> int>(1, g).Count + new Array<(int) -> int>(1, g).Count + (if new Array<(int) -> int>(1, g).Any() then 1 else 0) + g(1);
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
