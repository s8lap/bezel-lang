//! case: s39_3_6408
//! doc: spec
//! section: 39.3
//! title: a local assigned from a field is read after the owner is disposed
//! rule: a local bound from a member read or call through the variable or through such a holder
//! cites: 36.4, 39.3
//! expect: reject
//! diagnostic: Dispose()
//! issue: 9404
module Conf;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -9; end destructor;
end R;

public class H
  public owned F: R := new R(1);
end H;

public class Program
  public static method Main()
    var h := new H();
    var v: R? := null;
    v := h.F;
    h.Dispose();
    Console.WriteLine(v!.N);
  end Main;
end Program;
