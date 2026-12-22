//! case: s28_2_8820
//! doc: spec
//! section: 28.2
//! title: a caught exception kept in a collection raises DisposedAccessException at a read after
//!   its arm
//! rule: Checked mode — any instance member access on a logically-disposed instance
//! cites: 28.2, 28.11, 31.1
//! expect: run
//! flags: --checked-disposal
//! output: after
//!   disposed
//!   end
//! notes: The collection borrows the exception. Harvested from the #10003 review (probe h_arr).
module Conf;

public class H
  public owned Xs: Array<Exception> := new Array<Exception>();
  public method Add(e: Exception)
    Xs.Add(e);
  end Add;
end H;

public class Program
  public static method Nre(): int
    var s: string? := null;
    return s!.Length;
  end Nre;
  public static method Main(): int
    using var h := new H();
    try
      Console.WriteLine(Program.Nre());
    catch
      var e: Exception => h.Add(e),
    end try;
    Console.WriteLine("after");
    try
      Console.WriteLine(h.Xs[0].Message);
    catch
      DisposedAccessException => Console.WriteLine("disposed"),
    end try;
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
