//! case: s31_4_9960
//! doc: spec
//! section: 31.4
//! title: an IFailure arm takes library-marked, imported and local marked exceptions, and passes the rest
//! rule: an `IFailure` arm takes every `IFailure`-marked exception and lets every other exception,
//!   cancellation included, pass
//! cites: 31.4, 31.2.3, 2.8.4
//! expect: run
//! output: F
//!   F
//!   F
//!   E
//! issue: 8414
//! notes: F2 widened the exception type descriptors to three slots; the importing module's IFailure arm
//!   must still recognise a marked class built in another module. Harvested from the r43-c95-f2f3-ff
//!   review (catch half only; the cross-module `is` lines are a separate filed defect and are not
//!   asserted).
module App;

import Lib;

public class LocalMarked(message: string): Exception(message), IFailure
end LocalMarked;

public class Program
  public static method Try(kind: int)
    try
      if kind = 1 then R.RaiseIo(); end if;
      if kind = 2 then R.RaiseMarked(); end if;
      if kind = 3 then throw new LocalMarked("l"); end if;
      throw new InvalidOperationException("x");
    catch
      IFailure => Console.WriteLine("F"),
      Exception => Console.WriteLine("E")
    end;
  end Try;

  public static method Main()
    for var k in 1..4 do
      Program.Try(k);
    end for;
  end Main;
end Program;
