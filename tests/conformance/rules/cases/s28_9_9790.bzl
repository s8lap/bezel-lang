//! case: s28_9_9790
//! doc: spec
//! section: 28.9
//! title: borrowed IList and IReadOnlyList bindings over a field of function values never release the elements
//! rule: Function-typed fields, parameters, and locals are not subject to `owned` annotations and carry no disposal obligation
//! cites: 28.9, 28.3, 28.6, 4.4
//! expect: run
//! stdout: 1800
//! notes: Harvested from the #9616 review (r43-rev-c165-9616, probe field_borrow). The bindings v and
//!   r only borrow the field's array; a release through them would free closures the field still
//!   holds. Leak-only on the base (output unchanged); it guards the new element-release thunk
//!   against a double release.
module Conf;

public class Holder
  private owned _a: Array<(int) -> int>;

  public constructor()
    this._a := [];
    var g := lambda(x: int) => x + 1;
    this._a.Add(g);
  end constructor;

  public method View(): IList<(int) -> int>
    return this._a;
  end View;

  public method Ro(): IReadOnlyList<(int) -> int>
    return this._a;
  end Ro;
end Holder;

public class Program
  static method UseParam(l: IList<(int) -> int>): int
    var b := l;
    return b.Count + b[0](1);
  end UseParam;

  public static method Main(): int
    var t := 0;
    using var h := new Holder();
    for var i in 0 ..< 300 do
      var v := h.View();
      var r := h.Ro();
      t := t + v.Count + r.Count + v[0](i) - i + Program.UseParam(v);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
