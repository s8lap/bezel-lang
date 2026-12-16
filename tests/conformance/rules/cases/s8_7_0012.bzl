//! case: s8_7_0012
//! doc: spec
//! section: 8.7
//! title: the `Dispose` name over the FFI-boundary class's TYPE NAME is rejected
//! rule: a call or read `T.M` that none of them supplies names no member and is the
//!   same compile error: an instance method of the name does not supply it, there
//!   being no receiver
//! cites: 8.7, 26.5, 2.7
//! expect: reject
//! diagnostic: Dispose
//! issue: 10692
//! notes: THE SPEC VERDICT: Dispose() is an INSTANCE member of a class (§8.7), so
//!   through the TYPE NAME CString (§26.5 rule 2) no static member supplies it:
//!   compile error. Admitting twin: s8_7_0011 (the value spelling cs.Dispose()).
module App;
public class Program
  public static method Main(): int
    CString.Dispose();
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
