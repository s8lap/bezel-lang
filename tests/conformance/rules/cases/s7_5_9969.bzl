//! case: s7_5_9969
//! doc: spec
//! section: 7.5
//! title: a null-conditional read of a user Exception subclass own and inherited member is admitted
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access. The result type is always
//!   nullable
//! cites: 7.5, 31.4
//! expect: run
//! output: 3
//!   x
//! issue: 9942
//! notes: Both Code (declared on MyEx) and Message (inherited from Exception) exist, so both reads are
//!   performed on the non-null receiver. Harvested from the #9942 review (rev-m07m19).
module Conf;

public class MyEx: Exception
  public Code: int := 3;
  public constructor(m: string) base(m); end constructor;
end MyEx;

public class Program
  public static method Main()
    try
      throw new MyEx("x");
    catch
      var e: MyEx => do
        Console.WriteLine(e?.Code ?? -1);
        Console.WriteLine(e?.Message ?? "n");
      end
    end;
  end Main;
end Program;
