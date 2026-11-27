//! case: s28_9_9795
//! doc: spec
//! section: 28.9
//! title: owned IList locals of function values in a loop body and a nested block are each released once
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry no disposal obligation
//! cites: 28.9, 28.3, 4.4
//! expect: run
//! stdout: 499
//! notes: Harvested from the #9616 review (r43-rev-c165-9616, probe split/s4). Two owned lists per
//!   iteration for i > 100 (one in a nested block). Leak-only on the base. The plain `var` owned
//!   locals compile with the §28.3 implicit-disposal warning; that registered scope-end disposal
//!   is the path under test, so the warning is expected.
module Conf;

public class Program
  method MkList(): owned IList<(int) -> int>
    var arr: Array<(int) -> int> := [];
    var g := lambda(x: int) => x + 1;
    arr.Add(g);
    return arr;
  end MkList;

  public static method Main(): int
    var t := 0;
    var p := new Program();
    for var i in 0 ..< 300 do
      var a := p.MkList();
      if i > 100 then
        var c := p.MkList();
        t := t + c.Count;
      end if;
      t := t + a.Count;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
