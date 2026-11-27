//! case: s28_3_9753
//! doc: spec
//! section: 28.3
//! title: two distinct owned locals in one owning literal, by assignment and by constructor (accepting twin)
//! rule: **moved-from** — a later read is an error until reassigned
//! cites: 28.3, 15.4
//! expect: run
//! stdout: 4
module Conf;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Holder
  public owned items: OwningArray<Pt>;

  public constructor(owned xs: OwningArray<Pt>)
    this.items := xs;
  end constructor;
end Holder;

public class Program
  public static method Main()
    var arr: OwningArray<Pt> := [];
    var p := new Pt(1);
    var q := new Pt(2);
    arr := [p, q];
    var r := new Pt(3);
    var s := new Pt(4);
    using var h := new Holder([r, s]);
    Console.WriteLine(arr.Count + h.items.Count);
  end Main;
end Program;
