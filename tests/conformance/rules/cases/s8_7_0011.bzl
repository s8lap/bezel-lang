//! case: s8_7_0011
//! doc: spec
//! section: 8.7
//! title: the generated Dispose() on a VALUE of an FFI-boundary class still runs
//! rule: `Dispose()` is a member of a class type
//! cites: 8.7
//! expect: run
//! stdout: ok
//! issue: 10692
//! notes: Admitting twin of s8_7_0012. A VALUE of the FFI-boundary class CString
//!   (stdlib §10.1, a class) reaches the INSTANCE member Dispose(), which
//!   discharges its owned local.
module App;
public class Program
  public static method Main(): int
    var cs := CString.From("hello");
    cs.Dispose();
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
