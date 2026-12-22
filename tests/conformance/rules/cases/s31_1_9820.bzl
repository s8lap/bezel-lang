//! case: s31_1_9820
//! doc: spec
//! section: 31.1
//! title: an as cast of the catch binding cannot be assigned to a local outside the arm
//! rule: its source is the runtime, and its lifetime is the arm body's.
//! cites: 31.1, 28.3, 17.4
//! expect: reject
//! diagnostic: arm
//! issue: 10908
//! notes: x as T has the source of x. The bare keep := e is already rejected.
module Conf;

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
      var e: Exception => do keep := e as NullReferenceException; end,
    end try;
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
