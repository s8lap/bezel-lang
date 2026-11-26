//! case: l4_9_9920
//! doc: stdlib
//! section: 4.9
//! title: key views of the inner dictionaries of an OwningDictionary stay usable through lazy operators
//! rule: they stay valid while the collection lives and reflect subsequent mutations
//! cites: 4.9, 5
//! expect: run
//! output: 7
//!   3
//! notes: Harvested from the #9376 review (r43-rev-c100-9376-ff1, probe n6, narrowed to order-insensitive
//!   output: an OwningDictionary promises no iteration order). The inner keys longer than 2 are x22 and
//!   y333: 3 + 4 = 7. The outer view has two keys and Take(1) repeats one of them, so the array holds 3.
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
      var n := 0;
      for var inner in outer.Values do
        for var k in inner.Keys.Where(lambda(x) => x.Length > 2) do n := n + k.Length; end for;
      end for;
      using var all := outer.Keys.Concat(outer.Keys.Take(1)).ToArray();
      if j = 199 then
        Console.WriteLine(n.ToString());
        Console.WriteLine(all.Count);
      end if;
    end for;
    return 0;
  end Main;
end Program;
