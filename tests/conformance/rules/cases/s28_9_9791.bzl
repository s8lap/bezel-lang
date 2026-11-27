//! case: s28_9_9791
//! doc: spec
//! section: 28.9
//! title: an owned IList of function values moved into an `owned` field is released once, by the field
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry no disposal obligation
//! cites: 28.9, 28.3, 28.6, 4.4
//! expect: run
//! stdout: 600
//! notes: Harvested from the #9616 review (r43-rev-c165-9616, probe field_move). h.f := a transfers
//!   the owned local a into the owned field (K3.1) and displaces the field's previous list. Leak-
//!   only on the base; guards against a release at both the local's scope end and the field.
module Conf;

public class Holder
  public owned f: IList<(int) -> int>;

  public constructor()
    this.f := new Array<(int) -> int>(1);
  end constructor;
end Holder;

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
      using var h := new Holder();
      var a := p.MkList();
      h.f := a;
      t := t + h.f.Count + h.f[0](i) - i;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
