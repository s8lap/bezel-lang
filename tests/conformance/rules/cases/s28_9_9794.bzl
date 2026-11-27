//! case: s28_9_9794
//! doc: spec
//! section: 28.9
//! title: an owned IList of function values lent to a parameter and aliased by a var is released once
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry no disposal obligation
//! cites: 28.9, 28.3, 4.4
//! expect: run
//! stdout: 600
//! notes: Harvested from the #9616 review (r43-rev-c165-9616, probe split/s0 (trimmed to the alias and
//!   the borrowing call)). Sum borrows the list, `var b := a` is a borrow alias; neither may
//!   release the elements. Leak-only on the base. The plain `var` owned locals compile with the
//!   §28.3 implicit-disposal warning; that registered scope-end disposal is the path under test,
//!   so the warning is expected.
module Conf;

public class Program
  method MkList(): owned IList<(int) -> int>
    var arr: Array<(int) -> int> := [];
    var g := lambda(x: int) => x + 1;
    arr.Add(g);
    return arr;
  end MkList;

  static method Sum(l: IList<(int) -> int>, i: int): int
    var s := 0;
    for var f in l do
      s := s + f(i);
    end for;
    return s;
  end Sum;

  public static method Main(): int
    var t := 0;
    var p := new Program();
    for var i in 0 ..< 300 do
      var a := p.MkList();
      t := t + Program.Sum(a, i) - i;
      var b := a;
      t := t + b.Count;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
