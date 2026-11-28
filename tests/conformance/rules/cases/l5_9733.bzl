//! case: l5_9733
//! doc: stdlib
//! section: 5
//! title: Max and Min with a block selector that writes a holder return the projected values
//! rule: at value and runtime-managed substitutions no ownership attaches
//! cites: 5, 28.9, 4.6
//! expect: run
//! output: 93
//!   93
//!   93
//!   33
//! notes: Harvested from the #9558 review (r43-rev-c241-9558, probe p36_capture_holder_fwd; 3
//!   iterations rather than 200, so every line can be listed). The selector writes h.S and
//!   returns it; later writes to h.S must not change r or q.
module Conf;

public class Box
  public Id: int;
  public Name: string;
  public Other: string;
  public Maybe: string? := null;
  public constructor(id: int, name: string, other: string)
    this.Id := id;
    this.Name := name;
    this.Other := other;
  end constructor;
  public static method NameOf(b: Box): string => b.Name;
end Box;

public class Holder
  public S: string := "";
end Holder;

public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 3 do
      using var b1 := new Box(3, "n3", "o3");
      using var b2 := new Box(9, "n9", "o9");
      using var a := new Array<Box>();
      a.Add(b1);
      a.Add(b2);
      var h := new Holder();
      var r := a.Max(lambda(b) => do h.S := b.Id.ToString(); return h.S; end);
      h.S := "q";
      var q := a.Min(lambda(b) => do h.S := b.Id.ToString(); return h.S; end);
      h.S := "w";
      total += r.Length * 10 + q.Length;
      Console.WriteLine(r + q);
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
