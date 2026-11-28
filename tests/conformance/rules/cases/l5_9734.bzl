//! case: l5_9734
//! doc: stdlib
//! section: 5
//! title: Max and Min with a ?? selector over a nullable string field return the projected values
//! rule: at value and runtime-managed substitutions no ownership attaches
//! cites: 5, 28.9, 4.6
//! expect: run
//! stdout: 400
//! notes: Harvested from the #9558 review (r43-rev-c241-9558, probe p31_coalesce). b1.Maybe is
//!   null, b2.Maybe is m9.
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

public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 100 do
      using var b1 := new Box(3, "n3", "o3");
      using var b2 := new Box(9, "n9", "o9");
      b2.Maybe := "m9";
      using var a := new Array<Box>();
      a.Add(b1);
      a.Add(b2);
      var r := a.Max(lambda(b) => b.Maybe ?? "dd");
      var q := a.Min(lambda(b) => b.Maybe ?? "dd");
      total += r.Length + q.Length;
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
