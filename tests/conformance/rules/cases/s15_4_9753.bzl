//! case: s15_4_9753
//! doc: spec
//! section: 15.4
//! title: an owned parameter in a literal stored to the class's own owned field is consumed
//! rule: store into an `owned` field or owning-collection slot, including through a `set(owned)`
//!   accessor ([§23.3](#sec-block-form-properties)) and by `??=`, which consumes only on the
//!   path where it stores ([§7.7](#sec-null-coalescing-and-=)) | none — the declared slot announces
//!   (marker-free) | moved-from — a later read is an error until reassigned
//! cites: 15.4, 28.3.1, 28.5
//! expect: run
//! stdout: 400
module Conf;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Bag
  public owned items: OwningArray<Pt>;

  public constructor()
    this.items := [];
  end constructor;

  public method Put(owned p: Pt): int
    items := [p];
    return items[0].v;
  end Put;
end Bag;

public class Program
  public static method Main()
    using var b := new Bag();
    var acc := 0;
    for var i in 0 ..< 100 do
      acc := acc + b.Put(new Pt(4));
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
