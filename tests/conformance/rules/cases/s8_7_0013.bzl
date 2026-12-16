//! case: s8_7_0013
//! doc: spec
//! section: 8.7
//! title: using var over an FFI-boundary class value is admitted and the value is
//!   usable
//! rule: `Dispose()` is a member of a class type
//! cites: 8.7, 28.2
//! expect: run
//! stdout: 5
//! issue: 10692
//! notes: Admitting twin for the #10692 type-name rejection: using var discharges the
//!   owned CString through its Dispose, and the byte length of hello is 5 (stdlib
//!   §10.1).
module App;
public class Program
  public static method Main(): int
    using var cs := CString.From("hello");
    Console.WriteLine(cs.Length);
    return 0;
  end Main;
end Program;
