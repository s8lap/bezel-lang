//! case: s28_2_8819
//! doc: spec
//! section: 28.2
//! title: a caught exception kept in a field raises DisposedAccessException at a read after its
//!   arm
//! rule: Checked mode — any instance member access on a logically-disposed instance
//! cites: 28.2, 31.1
//! expect: run
//! flags: --checked-disposal
//! output: after
//!   disposed
//!   end
//! notes: The store through a method parameter is the recorded-trust field store, and checked mode
//!   is its backstop. A release that forgets the escape would reuse the block. Harvested from
//!   the #10003 review (probe h_field).
module Conf;

public class H
  public F: Exception? := null;
  public method Save(e: Exception)
    F := e;
  end Save;
  public method Get(): string => "got" + F!.Message;
end H;

public class Program
  public static method Nre(): int
    var s: string? := null;
    return s!.Length;
  end Nre;
  public static method Main(): int
    var h := new H();
    try
      Console.WriteLine(Program.Nre());
    catch
      var e: Exception => h.Save(e),
    end try;
    Console.WriteLine("after");
    try
      Console.WriteLine(h.Get());
    catch
      DisposedAccessException => Console.WriteLine("disposed"),
    end try;
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
