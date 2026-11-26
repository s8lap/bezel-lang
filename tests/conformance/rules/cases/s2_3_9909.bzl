//! case: s2_3_9909
//! doc: spec
//! section: 2.3
//! title: a user interface named IFailure shadows the built-in marker; System.IFailure still reaches it
//! rule: every other always-available name may be shadowed by local declarations under the
//!   normal name-resolution rules
//! cites: 2.3, 31.4
//! expect: run
//! output: S is-sys=True is-user=False
//!   U is-sys=False is-user=True
//!   O is-sys=False is-user=False
//! issue: 8414
module Conf;

public interface IFailure
end IFailure;

public class Mine(message: string): Exception(message), IFailure
end Mine;

public class Program
  public static method Raise(k: int)
    if k = 1 then throw new TimeoutException("t"); end;
    if k = 2 then throw new Mine("m"); end;
    throw new InvalidOperationException("o");
  end Raise;

  public static method Main()
    for var k in 1..3 do
      try
        Program.Raise(k);
      catch
        System.IFailure => Console.Write("S "),
        IFailure => Console.Write("U "),
        Exception => Console.Write("O ")
      end;
      try
        Program.Raise(k);
      catch
        var e: Exception => Console.WriteLine($"is-sys={e is System.IFailure} is-user={e is IFailure}")
      end;
    end for;
  end Main;
end Program;
