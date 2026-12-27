//! case: s39_3_6407
//! doc: spec
//! section: 39.3
//! title: a field is read after its disposal where a property setter stored a new value
//! rule: no call (a constructor's included), accessor read or write
//! cites: 37.1, 39.3
//! expect: run
//! output: 5
//! issue: 7436
module Conf;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -9; end destructor;
end R;

public class H
  private owned F: R := new R(1);
  public property Size: int
    get => 1;
    set => do F := new R(value); end;
  end Size;
  public method Renew(): int
    F.Dispose();
    Size := 5;
    return F.N;
  end Renew;
end H;

public class Program
  public static method Main()
    using var h := new H();
    Console.WriteLine(h.Renew());
  end Main;
end Program;
