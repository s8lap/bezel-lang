//! case: s31_1_9821
//! doc: spec
//! section: 31.1
//! title: a record holding the catch binding cannot be assigned to a local outside the arm
//! rule: its source is the runtime, and its lifetime is the arm body's.
//! cites: 31.1, 9.7
//! expect: reject
//! diagnostic: arm
//! issue: 10908
module Conf;

public record R(E: Exception?, N: int);

public class Program
  public static method Nre(): int
    var s: string? := null;
    return s!.Length;
  end Nre;
  public static method Main(): int
    var keep: R? := null;
    try
      Console.WriteLine(Program.Nre());
    catch
      var e: Exception => do keep := new R(e, 1); end,
    end try;
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
