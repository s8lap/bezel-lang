module P;
public sealed class Q
  public N: int := 1;
end Q;
public sealed class R
  public owned f: Q? := new Q();
  public constructor(g: Reg)
    g.Keep(this);
  end constructor;
end R;
public sealed class Reg
  private r: R? := null;
  public method Keep(x: R)
    r := x;
  end Keep;
  public method Peek(): Q => r!.f!;
end Reg;
public class Program
  static method W(owned q: Q?) end W;
  public static method Main()
    var g := new Reg();
    var a := new R(g);
    var b := g.Peek();
    var c := move a.f;
    using var t := Domain.Spawn(W, move c);
    Console.WriteLine(b.N);
  end Main;
end Program;
