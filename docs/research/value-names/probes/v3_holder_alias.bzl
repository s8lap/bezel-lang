// the field moved through an alias of the holder
module P;
public sealed class Q
  public N: int := 1;
  destructor Console.WriteLine("Q disposed"); end destructor;
end Q;
public sealed class R
  public owned f: Q?;
  public constructor(owned q: Q) f := q; end constructor;
  public method Take(): owned Q? => move f;
  public property F: Q? => f;
end R;
public class Program
  static method W(owned q: Q?) end W;
  static method Two(p: R, q: R)
    var b := p.f;
    var c := move q.f;
    using var t := Domain.Spawn(W, move c);
    Console.WriteLine(b!.N);
  end Two;
  public static method Main()
    using var a := new R(new Q());
    var h := a;
    var b := a.f;
    var c := move h.f;
    using var t := Domain.Spawn(W, move c);
    Console.WriteLine(b!.N);
  end Main;
end Program;
