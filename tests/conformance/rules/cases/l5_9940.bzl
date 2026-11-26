//! case: l5_9940
//! doc: stdlib
//! section: 5
//! title: Union of a dictionary key view with a SelectMany of inner key views yields the first input first
//! rule: `Distinct` and `Union` yield first occurrences in encounter order (`Union`: first input, then the
//!   second)
//! cites: 5, 4.9
//! expect: run
//! output: x22
//!   zz
//!   5
//! notes: Harvested from the #9376 review (r43-rev-c100-9376-ff1, probe p7, with the Clear moved out of the
//!   enumeration). The first input is x22, zz; the second yields x1, x22, y1, y333 in an unspecified
//!   order, so only the first two elements (the first input) and the count are asserted: x22 and zz, then
//!   5 distinct keys (x22, zz, x1, y1, y333).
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
      var o := new Dictionary<string, int>();
      o["x22"] := 1; o["zz"] := 2;
      var more := outer.Values.SelectMany(lambda(inner) => inner.Keys.Where(lambda(x) => x.Length > 1));
      var more2 := outer.Values.SelectMany(lambda(inner) => inner.Keys.Where(lambda(x) => x.Length > 1));
      var cnt := o.Keys.Union(more).Count();
      if j = 199 then
        for var s in o.Keys.Union(more2).Take(2) do Console.WriteLine(s); end for;
        Console.WriteLine(cnt.ToString());
      end if;
      outer.Clear();
    end for;
    return 0;
  end Main;
end Program;
