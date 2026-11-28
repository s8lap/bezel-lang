//! case: l5_9731
//! doc: stdlib
//! section: 5
//! title: Min with a string-field selector stored into a holder keeps its value after the field is overwritten
//! rule: at value and runtime-managed substitutions no ownership attaches
//! cites: 5, 28.9, 4.6
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9558 review (r43-rev-c241-9558, probe
//!   p25_result_into_holder_then_mutate). Min over n3, n9 is n3 (length 2); b1.Name is
//!   overwritten with x, and h.S still reads n3.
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
    for var i in 0 ..< 100 do
      using var b1 := new Box(3, "n3", "o3");
      using var b2 := new Box(9, "n9", "o9");
      using var a := new Array<Box>();
      a.Add(b1);
      a.Add(b2);
      var h := new Holder();
      h.S := a.Min(lambda(b) => b.Name);
      b1.Name := "x";
      total += h.S.Length;
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
