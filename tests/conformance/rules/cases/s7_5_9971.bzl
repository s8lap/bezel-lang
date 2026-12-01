//! case: s7_5_9971
//! doc: spec
//! section: 7.5
//! title: a null-conditional Message read on an Exception is not assignable to an int local
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access. The result type is always
//!   nullable
//! cites: 7.5, 31.4, 5.1
//! expect: reject
//! diagnostic: nullable
//! issue: 9980
//! notes: Exception.Message is a string (§31.4) and `e?.Message` is that type made nullable, so it does
//!   not convert to int, exactly as the plain read `e.Message` does not. Accepting twin: the next
//!   case reads into a string? local. Harvested from the #9980 review (rev-m07m19).
module Conf;

public class Program
  public static method Main()
    try
      throw new Exception("x");
    catch
      var e: Exception => do
        var m: int := e?.Message;
        Console.WriteLine(m);
      end
    end;
  end Main;
end Program;
