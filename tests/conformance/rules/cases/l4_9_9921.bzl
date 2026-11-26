//! case: l4_9_9921
//! doc: stdlib
//! section: 4.9
//! title: terminal operators over a SelectMany of inner key views yield strings that outlive the table
//! rule: they stay valid while the collection lives and reflect subsequent mutations
//! cites: 4.9, 28.9, 5
//! expect: run
//! stdout: y333,y333,4
//! notes: Harvested from the #9376 review (r43-rev-c100-9376-ff1, probe p20, narrowed to order-insensitive
//!   output). The four inner keys are x1, x22, y1, y333. t is the greatest key longer than 2 in ascending
//!   order: y333; u is the maximum key: y333; cnt is 4. The strings are read after the table is cleared.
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
      var cnt := outer.Values.SelectMany(lambda(inner) => inner.Keys.Skip(0)).Count();
      var t := outer.Values.SelectMany(lambda(inner) => inner.Keys.Where(lambda(x) => x.Length > 2))
        .OrderBy(lambda(x) => x).Last();
      var u := outer.Values.SelectMany(lambda(inner) => inner.Keys.Skip(0)).Max();
      outer.Clear();
      if j = 199 then Console.WriteLine(t + "," + u + "," + cnt.ToString()); end if;
    end for;
    return 0;
  end Main;
end Program;
