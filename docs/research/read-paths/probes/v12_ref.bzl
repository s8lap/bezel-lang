module P;
public sealed class Q
  public N: int := 1;
end Q;
public sealed class R
  public owned f: Q? := new Q();
end R;
public class Program
  static method Pick(d: R, ref b: Q)
    b := d.f!;
  end Pick;
  static method W(owned q: Q?) end W;
  public static method Main()
    using var a := new R();
    using var d := new R();
    var b: Q := a.f!;
    Pick(d, ref b);
    var c := move d.f;
    using var t := Domain.Spawn(W, move c);
    Console.WriteLine(b.N);
  end Main;
end Program;
