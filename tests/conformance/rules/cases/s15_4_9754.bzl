//! case: s15_4_9754
//! doc: spec
//! section: 15.4
//! title: two literal stores of owned locals into one owned field via a borrowed receiver are admitted
//! rule: store into an `owned` field or owning-collection slot, including through a `set(owned)`
//!   accessor ([§23.3](#sec-block-form-properties)) and by `??=`, which consumes only on the
//!   path where it stores ([§7.7](#sec-null-coalescing-and-=)) | none — the declared slot announces
//!   (marker-free) | moved-from — a later read is an error until reassigned
//! cites: 15.4, 28.3.1, 28.5
//! expect: run
//! stdout: 200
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

  public method Swap(): int
    var p := new Pt(1);
    var q := new Pt(2);
    items := [p];
    items := [q];
    return items[0].v;
  end Swap;
end Bag;

public class Program
  public static method Run(b: Bag): int => b.Swap();

  public static method Main()
    using var b := new Bag();
    var acc := 0;
    for var i in 0 ..< 100 do
      acc := acc + Program.Run(b);
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
