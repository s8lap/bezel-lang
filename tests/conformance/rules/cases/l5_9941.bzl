//! case: l5_9941
//! doc: stdlib
//! section: 5
//! title: a nested SelectMany over owning-dictionary values, ordered, is enumerated through its callbacks
//! rule: is **retained by the returned query value until enumeration**
//! cites: 5, 4.9
//! expect: run
//! output: x1
//!   x22
//!   y1
//!   y333
//! notes: Harvested from the #9376 review (r43-rev-c100-9376-ff1, probe p15, with the Clear moved out of the
//!   enumeration). The four inner keys x1, x22, y1, y333 are enumerated in ascending order of their own
//!   value.
module Conf;

public class Program
  public static method Main(): int
    for var j in 0 ..< 200 do
      using var top := new OwningDictionary<string, OwningDictionary<string, Dictionary<string, int>>>();
      var mid := new OwningDictionary<string, Dictionary<string, int>>();
      var a := new Dictionary<string, int>(); a["x1"] := 1; a["x22"] := 2;
      mid["a"] := a;
      var b := new Dictionary<string, int>(); b["y1"] := 1; b["y333"] := 3;
      mid["b"] := b;
      top["m"] := move mid;
      for var s in top.Values.SelectMany(lambda(m) => m.Values.SelectMany(lambda(inner) => inner.Keys.Skip(0)))
          .OrderBy(lambda(x) => x) do
        if j = 199 then Console.WriteLine(s); end if;
      end for;
      top.Clear();
    end for;
    return 0;
  end Main;
end Program;
