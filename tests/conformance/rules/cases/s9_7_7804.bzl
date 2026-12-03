//! case: s9_7_7804
//! doc: spec
//! section: 9.7
//! title: a record built from a temporary nested record that carries a borrow is rejected
//! rule: has a lifetime that ends at the construction expression, so the record would immediately outlive that borrow's source
//! cites: 9.7
//! expect: reject
//! diagnostic: temporary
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
