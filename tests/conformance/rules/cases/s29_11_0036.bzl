//! case: s29_11_0036
//! doc: spec
//! section: 29.11
//! title: the provenance warning follows a stored GroupBy to its initializer
//! rule: or a local variable whose traced provenance is such a call: the trace follows a stored query to the expression it was bound from
//! cites: 29.11
//! expect: warn
//! diagnostic: provenance
//! issue: 9464
module Conf;

public class Item
  public Id: int := 1;
end Item;

public class Program
  static method Hold(n: int): IEnumerable<Item>
    for var i in 0 ..< n do
      yield return new Item();
    end for;
  end Hold;

  public static method Main()
    var groups := Hold(3).GroupBy(lambda(p) => p.Id);
    for var g in groups do
      var f := g.First();
      Console.WriteLine("g");
    end for;
  end Main;
end Program;
