//! case: s7_5_9968
//! doc: spec
//! section: 7.5
//! title: a null-conditional ParamName read on an ArgumentException is admitted
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access. The result type is always
//!   nullable
//! cites: 7.5, 31.4
//! expect: run
//! output: p
//! issue: 9942
//! notes: ArgumentException declares ParamName (§31.4) and the receiver is non-null, so the access is
//!   performed and yields "p". Harvested from the #9942 review (rev-m07m19).
module Conf;

public class Program
  public static method Main()
    try
      throw new ArgumentException("m", "p");
    catch
      var e: ArgumentException => do
        var s: string? := e?.ParamName;
        Console.WriteLine(s ?? "n");
      end
    end;
  end Main;
end Program;
