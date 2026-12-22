//! case: s31_4_9991
//! doc: spec
//! section: 31.4
//! title: an InnerException bound to an inferred local reads its Message
//! rule: public readonly property InnerException: Exception?
//! cites: 31.4
//! expect: run
//! output: q
//!   end
//! issue: 10904
module Conf;

public class B
  public static readonly X: int := B.F();
  private static method F(): int
    throw new Exception("q");
  end F;
end B;

public class Program
  public static method Main(): int
    try
      Console.WriteLine(B.X);
    catch
      e: TypeInitializationException => do
        var i := e.InnerException;
        if i <> null then Console.WriteLine(i.Message); end if;
        Console.WriteLine("end");
      end;
    end try;
    return 0;
  end Main;
end Program;
