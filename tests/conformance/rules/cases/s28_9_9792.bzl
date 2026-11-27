//! case: s28_9_9792
//! doc: spec
//! section: 28.9
//! title: an owned IList of function values, iterated and grown by an element copy, releases each slot once
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry no disposal obligation
//! cites: 28.9, 28.3, 4.4
//! expect: run
//! stdout: 2400
//! notes: Harvested from the #9616 review (r43-rev-c165-9616, probe multi_elem). The list holds g, h,
//!   g (g appears twice); iterating it and Add(a[0]) put the same closure in a fourth slot. Leak-
//!   only on the base; guards a per-slot double release. The plain `var` owned locals compile
//!   with the §28.3 implicit-disposal warning; that registered scope-end disposal is the path
//!   under test, so the warning is expected.
module Conf;

public class Program
  method MkList(): owned IList<(int) -> int>
    var arr: Array<(int) -> int> := [];
    var g := lambda(x: int) => x + 1;
    var h := lambda(x: int) => x + 2;
    arr.Add(g);
    arr.Add(h);
    arr.Add(g);
    return arr;
  end MkList;

  public static method Main(): int
    var t := 0;
    var p := new Program();
    for var i in 0 ..< 300 do
      var a := p.MkList();
      var s := 0;
      for var f in a do
        s := s + f(i);
      end for;
      a.Add(a[0]);
      t := t + a.Count + s - 3 * i;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
