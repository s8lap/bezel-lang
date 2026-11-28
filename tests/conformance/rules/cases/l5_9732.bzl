//! case: l5_9732
//! doc: stdlib
//! section: 5
//! title: a Max with a string-field selector returned from a method keeps its value after the field changes
//! rule: at value and runtime-managed substitutions no ownership attaches
//! cites: 5, 28.9, 4.6
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9558 review (r43-rev-c241-9558, probe p26_return_then_mutate).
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
  public static method Pick(a: Array<Box>): string
    return a.Max(lambda(b) => b.Name);
  end Pick;

  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 100 do
      using var b1 := new Box(3, "n3", "o3");
      using var b2 := new Box(9, "n9", "o9");
      using var a := new Array<Box>();
      a.Add(b1);
      a.Add(b2);
      var r := Pick(a);
      b2.Name := "zzz";
      total += r.Length;
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
