//! case: s39_3_6406
//! doc: spec
//! section: 39.3
//! title: a field is read after its disposal where a call may have stored a new value
//! rule: a read of `r.f` itself after an explicit `r.f.Dispose()` or `r.f.DisposeAsync()` that
//!   dominates it in the same window — a second `r.f.Dispose()` or `r.f.DisposeAsync()` there
//!   excepted
//! cites: 39.3, 37.1
//! expect: run
//! output: 7
//!   8
module Conf;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -9; end destructor;
end R;

public class H
  private owned F: R := new R(1);
  private method Renew() F := new R(7); end Renew;
  public method ByCall(): int
    F.Dispose();
    F.Dispose();
    Renew();
    return F.N;
  end ByCall;
  public method ByStore(): int
    F.Dispose();
    F := new R(8);
    return F.N;
  end ByStore;
end H;

public class Program
  public static method Main()
    using var h := new H();
    Console.WriteLine(h.ByCall());
    Console.WriteLine(h.ByStore());
  end Main;
end Program;
