//! case: s28_7_0914
//! doc: spec
//! section: 28.7
//! title: a plain out slot of move-only type may not be reassigned while an element is borrowed
//! rule: and so is that of a plain `out` parameter of move-only type, where the marker is redundant
//! cites: 28.7, 28.3.1, 28.1
//! expect: reject
//! diagnostic: `r`
module Conf;

public sealed class Item(name: string)
  public property Name: string => name;
end Item;

public class Program
  public static method Make(out r: [2 owned]Item?)
    r := [new Item("a"), null];
    var s := r[0];
    r := [new Item("b"), null];
    Console.WriteLine(s!.Name);
  end Make;

  public static method Main()
    Make(out var r);
    Console.WriteLine(r[0]!.Name);
  end Main;
end Program;
