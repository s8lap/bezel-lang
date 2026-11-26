//! case: l4_8_9921
//! doc: stdlib
//! section: 4.8
//! title: Dictionary Keys views after a Remove, a re-add and an indexer-set follow the entry order
//! rule: Removing a key and re-adding it places it at the end of the iteration order; an indexer-set on a
//!   present key updates the entry in place and keeps its position.
//! cites: 4.8, 5
//! expect: run
//! output: 3
//!   alpha
//!   gamma
//!   delta
//!   alpha
//!   gamma
//!   delta
//! notes: Harvested from the #9376 review (r43-rev-c100-9376-ff1, probe n15). Count is 3. After Remove(beta)
//!   and the add of delta the entry order is alpha, gamma, delta; the indexer-set on alpha keeps its
//!   position, so the second array is the same three keys in the same order.
module Conf;

public class Program
  public static method Main(): int
    for var j in 0 ..< 200 do
      using var d := new Dictionary<string, int>();
      d["alpha"] := 1; d["beta"] := 2; d["gamma"] := 3;
      var a := d.Keys.Where(lambda(x) => x.Length > 0).Count();
      _ := d.Remove("beta");
      d["delta"] := 4;
      using var r := d.Keys.Where(lambda(x) => x.Length > 0).ToArray();
      d["alpha"] := 9;
      using var r2 := d.Keys.Skip(0).ToArray();
      if j = 199 then
        Console.WriteLine(a.ToString());
        for var s in r do Console.WriteLine(s); end for;
        for var s in r2 do Console.WriteLine(s); end for;
      end if;
    end for;
    return 0;
  end Main;
end Program;
