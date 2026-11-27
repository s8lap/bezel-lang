//! case: s28_3_1_9751
//! doc: spec
//! section: 28.3.1
//! title: a later constructor argument reading the binding an owning-literal argument consumed is rejected
//! rule: **moved-from** — a later read is an error until reassigned
//! cites: 28.3.1, 28.3, 22.5, 15.4
//! expect: reject
//! diagnostic: already moved out
//! notes: Harvested from the #9649 review (r43-rev-c147-9649, probe a14_ctor_init_later). The same
//!   read-after-consume as s28_3_1_9750 at a constructor call: the literal `[p]` is context-typed by
//!   the owned constructor parameter and consumes `p`; the later `p.v` argument reads it afterwards.
//!   The Holder class owns its array in a field and is bound by `using var`.
module Conf;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Holder
  public owned items: OwningArray<Pt>;
  public tag: int;

  public constructor(xs: owned OwningArray<Pt>, tag: int)
    this.items := xs;
    this.tag := tag;
  end constructor;
end Holder;

public class Program
  public static method Main(): int
    var p := new Pt(8);
    using var h := new Holder([p], p.v);
    Console.WriteLine(h.tag);
    return 0;
  end Main;
end Program;
