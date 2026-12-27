//! case: s9_7_7804
//! doc: spec
//! section: 9.7
//! title: a record may be built from a nested record made in place, whose borrow has a named source
//! rule: `new Box(new G(src), log)` over the locals `src` and `log` is admitted
//! cites: 9.7, 36.5
//! expect: run
//! output: 5
//! issue: 11615
module Conf;

public class Disp
  public N: int;
  public constructor(n: int)
    N := n;
  end constructor;
end Disp;

public record G(V: Disp);
public record Box(V: G, Log: Disp);

public class C
  public static method Main()
    var lg := new Disp(1);
    var src := new Disp(5);
    var w0 := new Box(new G(src), lg);
    Console.WriteLine(w0.V.V.N);
  end Main;
end C;
