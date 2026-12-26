//! case: s41_1_6403
//! doc: spec
//! section: 41.1
//! title: a local that names an element of a borrowing collection does not borrow from that
//!   collection
//! rule: A borrowing collection is a transit point, not a source: an element read from it borrows
//!   from the original holders
//! cites: 41.1, 39.1
//! expect: run
//! output: 1
//!   3
module Conf;

public class Item
  public Group: int;
  public N: int;
  public constructor(group: int, n: int) Group := group; N := n; end constructor;
end Item;

public class Program
  static method Firsts(items: Array<Item>): owned Array<Item>
    using var groups := new OwningDictionary<int, Array<Item>>();
    for var item in items do
      if not groups.ContainsKey(item.Group) then
        groups.Add(item.Group, new Array<Item>());
      end;
      groups[item.Group].Add(item);
    end;
    var firsts := new Array<Item>();
    for var group in groups.Keys do
      var bucket := groups[group];
      var first := bucket[0];
      firsts.Add(first);
    end;
    return firsts;
  end Firsts;

  public static method Main()
    using var a := new Item(1, 1);
    using var b := new Item(1, 2);
    using var c := new Item(2, 3);
    using var items: Array<Item> := [a, b, c];
    using var firsts := Program.Firsts(items);
    for var item in firsts do Console.WriteLine(item.N); end;
  end Main;
end Program;
