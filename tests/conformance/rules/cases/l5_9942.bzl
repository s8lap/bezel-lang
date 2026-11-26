//! case: l5_9942
//! doc: stdlib
//! section: 5
//! title: GroupBy over a SelectMany of inner key views groups equal keys and keeps every element
//! rule: is **retained by the returned query value until enumeration**
//! cites: 5, 4.9
//! expect: run
//! output: 4
//!   6
//! notes: Harvested from the #9376 review (r43-rev-c100-9376-ff1, probe p16, with the Clear moved out of the
//!   enumeration and order-insensitive output). The sequence is x1, x22, x1 for one inner dictionary and
//!   y1, y333, y1 for the other (Take(1) repeats the first key): 6 elements in 4 groups (x1 and y1 hold
//!   two each).
module Conf;

public class Program
  public static method Main(): int
    for var j in 0 ..< 200 do
      using var outer := new OwningDictionary<string, Dictionary<string, int>>();
      var a := new Dictionary<string, int>();
      a["x1"] := 1; a["x22"] := 2;
      outer["a"] := a;
      var b := new Dictionary<string, int>();
      b["y1"] := 1; b["y333"] := 3;
      outer["b"] := b;
      var groups := 0;
      var total := 0;
      for var g in outer.Values.SelectMany(lambda(inner) => inner.Keys.Concat(inner.Keys.Take(1)))
          .GroupBy(lambda(x) => x) do
        groups := groups + 1;
        for var s in g do total := total + 1; end for;
      end for;
      outer.Clear();
      if j = 199 then
        Console.WriteLine(groups.ToString());
        Console.WriteLine(total.ToString());
      end if;
    end for;
    return 0;
  end Main;
end Program;
