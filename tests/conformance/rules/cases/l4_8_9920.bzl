//! case: l4_8_9920
//! doc: stdlib
//! section: 4.8
//! title: Where and Take over a Dictionary Keys view in a method of the owning class follow insertion order
//! rule: The `Keys` and `Values` views enumerate in this order, so over one state of the dictionary the n-th
//!   key and the n-th value are those of the n-th entry
//! cites: 4.8, 5
//! expect: run
//! output: alpha
//!   gamma
//!   19
//! notes: Harvested from the #9376 review (r43-rev-c100-9376-ff1, probe n5). Keys are alpha, beta, gamma in
//!   insertion order. Names: the first loop keeps alpha and gamma (length 5, beta has 4), adding 10; the
//!   second loop takes alpha and beta, adding 5 + 4 = 9; 19. The array holds alpha, gamma.
module Conf;

public class Holder
  public owned m: Dictionary<string, int>;

  public constructor()
    m := new Dictionary<string, int>();
    m["alpha"] := 1; m["beta"] := 2; m["gamma"] := 3;
  end constructor;

  public method Names(): int
    var n := 0;
    for var k in this.m.Keys.Where(lambda(x) => x.Length > 4) do n := n + k.Length; end for;
    for var k in m.Keys.Take(2) do n := n + k.Length; end for;
    return n;
  end Names;
end Holder;

public class Program
  public static method Main(): int
    for var j in 0 ..< 200 do
      using var h := new Holder();
      using var a := h.m.Keys.Where(lambda(x) => x.Length > 4).ToArray();
      var n := h.Names();
      if j = 199 then
        for var s in a do Console.WriteLine(s); end for;
        Console.WriteLine(n.ToString());
      end if;
    end for;
    return 0;
  end Main;
end Program;
