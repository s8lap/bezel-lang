//! case: s7_5_9972
//! doc: spec
//! section: 7.5
//! title: a null-conditional Message read on an Exception is assignable to a string? local
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access. The result type is always
//!   nullable
//! cites: 7.5, 31.4, 5.1
//! expect: run
//! output: x
//! issue: 9980
//! notes: Accepting twin of the previous case: the nullable string result is stored into a string? local
//!   and the receiver is non-null, so Message (x) is printed. Harvested from the #9980 review
//!   (rev-m07m19).
module Conf;

public class Program
  public static method Main()
    try
      throw new Exception("x");
    catch
      var e: Exception => do
        var m: string? := e?.Message;
        Console.WriteLine(m ?? "n");
      end
    end;
  end Main;
end Program;
