//! case: s31_1_9822
//! doc: spec
//! section: 31.1
//! title: an extension property returning the catch binding cannot be assigned outside the arm
//! rule: its source is the runtime, and its lifetime is the arm body's.
//! cites: 31.1, 26.2, 28.3
//! expect: reject
//! diagnostic: arm
//! issue: 10908
module Conf;

extension Exception
  public property Me: Exception => this;
end;

public class Program
  public static method Nre(): int
    var s: string? := null;
    return s!.Length;
  end Nre;
  public static method Main(): int
    var keep: Exception? := null;
    try
      Console.WriteLine(Program.Nre());
    catch
      var e: Exception => do keep := e.Me; end,
    end try;
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
