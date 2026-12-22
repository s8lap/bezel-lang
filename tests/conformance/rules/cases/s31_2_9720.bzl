//! case: s31_2_9720
//! doc: spec
//! section: 31.2
//! title: a superseded runtime exception is recorded on the one that replaced it
//! rule: **The superseded exception is recorded before it is dropped.**
//! cites: 31.2, 31.4
//! expect: run
//! flags: --checked-disposal
//! output: 1
//!   1
//! notes: A null dereference is superseded by a division by zero raised in the finally block.
//!   Harvested from the #10003 review (probe supersede).
module Conf;

public class Program
  public static method Nre(): int
    var s: string? := null;
    return s!.Length;
  end Nre;
  public static method Main(): int
    for var i in 0..<2 do
      try
        try
          Console.WriteLine(Program.Nre());
        finally
          var z := 0;
          Console.WriteLine(1 / z);
        end try;
      catch
        var o: Exception => Console.WriteLine(o.SupersededChain.Count),
      end try;
    end for;
    return 0;
  end Main;
end Program;
