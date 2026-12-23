module M;
import System;
public class H
  private owned _q: Array<int> := new Array<int>();
  public constructor() _q.Add(3); end constructor;
  public method Q(): Array<int> => _q;
end H;
public class P
  public static method Main(): int
    using var h := new H();
    var f: () -> IEnumerable<int> := h.Q;
    for var i in 0..<3 do
      using var e := f();
      for var x in e do Console.WriteLine(x); end;
    end;
    return 0;
  end Main;
end P;
