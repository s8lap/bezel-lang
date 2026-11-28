//! case: l5_9730
//! doc: stdlib
//! section: 5
//! title: Max with a string-field selector keeps the winner's value after the source field is overwritten
//! rule: at value and runtime-managed substitutions no ownership attaches
//! cites: 5, 28.9, 4.6
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9558 review (r43-rev-c241-9558, probe p01_mutate_after). The result
//!   of Max<U>(selector) at U = string is a runtime-managed value, so no ownership attaches:
//!   strings are immutable (spec 4.6), so overwriting b2.Name afterwards cannot change the
//!   result.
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
      using var a := new Array<Box>();
      a.Add(b1);
      a.Add(b2);
      var r := a.Max(lambda(b) => b.Name);
      b2.Name := "zz" + i.ToString();
      total += r.Length;
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
