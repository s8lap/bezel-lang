//! case: s7_5_6103
//! doc: spec
//! section: 7.5
//! title: The ?. spelling performs a method call at a NULLABLE record receiver (the admitting twin)
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 26.5, 26.1, 9.4
//! expect: run
//! stdout: q
//! notes: From the #10628 lane (r47-m10-nullcond-record). The ADMITTING TWIN of the non-nullable
//!   record receiver: the same member, the same argument, the same receiver shape — only the
//!   receiver's nullability differs. The receiver is PRESENT here, so the access performs and the
//!   result is the member's value lifted to nullable (7.5). A fix that broke the nullable record
//!   receiver would fail this case.
module Conf;

public record R<T>(tag: T)
  public method Get(x: T): T
    return x;
  end Get;
end R;

public class Prog
  public static method Main()
    var r: R<string>? := new R<string>("!");
    var a := r?.Get("q");
    Console.WriteLine(a ?? "-");
  end Main;
end Prog;
