//! case: s15_4_9755
//! doc: spec
//! section: 15.4
//! title: a constructor argument read before a later literal argument consumes the same local is admitted
//! rule: For owning targets, the literal's element expressions must produce owned values; ownership
//!   transfers from each expression into the constructed collection.
//! cites: 15.4, 28.3.1
//! expect: run
//! stdout: 600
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

  public constructor(tag: int, owned xs: OwningArray<Pt>)
    this.tag := tag;
    this.items := xs;
  end constructor;
end Holder;

public class Program
  public static method Main()
    var acc := 0;
    for var i in 0 ..< 100 do
      var p := new Pt(3);
      using var h := new Holder(p.v, [p]);
      acc := acc + h.tag + h.items[0].v;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
