//! case: s28_3_9752
//! doc: spec
//! section: 28.3
//! title: an owned local named twice in one owning literal passed to a constructor is read after its move
//! rule: **moved-from** — a later read is an error until reassigned
//! cites: 28.3, 15.4
//! expect: reject
//! diagnostic: already moved out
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
    var p := new Pt(3);
    using var h := new Holder([p, p]);
    Console.WriteLine(h.items.Count);
  end Main;
end Program;
