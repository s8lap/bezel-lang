//! case: s22_5_7802
//! doc: spec
//! section: 22.5
//! title: omitted collection-literal defaults over a throw edge and a named argument: fresh at each call
//! rule: The expression is re-evaluated every time a caller omits the parameter
//! cites: 22.5, 15.4
//! expect: run
//! stdout: t=103700
module Conf;

public class Program
  public static method F(n: int, xs: Array<int> := [1, 2, 3]): int
    if n < 0 then
      throw new Exception("neg");
    end;
    return n + xs.Count;
  end F;
  public static method G(m: Dictionary<string, int> := ["a": 1], q: LinkedList<int> := [1, 2]): int
    return m.Count + q.Count;
  end G;
  public static method Main(): int
    var t := 0;
    for var i in 0..<200 do
      t := t + F(i) + F(i) * F(1) + G() + G(q := [5]);
      try
        t := t + F(-1);
      catch Exception =>
        t := t + 1;
      end;
    end;
    Console.WriteLine($"t={t}");
    return 0;
  end Main;
end Program;
