//! case: s28_9_9793
//! doc: spec
//! section: 28.9
//! title: an owned IList of function values held across an await is released once at scope end
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry no disposal obligation
//! cites: 28.9, 28.3, 30.1
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9616 review (r43-rev-c165-9616, probe async_local). The async sibling of
//!   the registered-disposal arm: the owned list lives in an async method frame across a
//!   suspension point. Leak-only on the base. The plain `var` owned locals compile with the §28.3
//!   implicit-disposal warning; that registered scope-end disposal is the path under test, so the
//!   warning is expected.
module Conf;

import System.Threading;

public class Program
  method MkList(): owned IList<(int) -> int>
    var arr: Array<(int) -> int> := [];
    var g := lambda(x: int) => x + 1;
    arr.Add(g);
    return arr;
  end MkList;

  async method Work(p: Program, i: int): Task<int>
    var a := p.MkList();
    await Task.Delay(1);
    return a.Count;
  end Work;

  public static async method Main(): Task<int>
    var t := 0;
    var p := new Program();
    for var i in 0 ..< 200 do
      t := t + await p.Work(p, i);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
