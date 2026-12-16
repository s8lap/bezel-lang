//! case: s7_5_6101
//! doc: spec
//! section: 7.5
//! title: The ?. spelling performs a method call at a NON-NULLABLE record receiver
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 26.5, 26.1, 9.4
//! expect: run
//! stdout: q
//! notes: From the #10628 lane (r47-m10-nullcond-record). A record receiver is a VALUE, not a pointer
//!   (9.4: `this` binds a borrow of the receiver value), and a record member takes `this` as the
//!   ADDRESS of the by-value receiver (26.1). The receiver is NOT nullable, so it is never null: the
//!   access always performs and the result is the member's value lifted to nullable (7.5). The `.`
//!   spelling of the same member on the same receiver performs the access too (26.5 rule 2).
module Conf;

public record R<T>(tag: T)
  public method Get(x: T): T
    return x;
  end Get;
end R;

public class Prog
  public static method Main()
    var r := new R<string>("!");
    var a := r?.Get("q");
    Console.WriteLine(a ?? "-");
  end Main;
end Prog;
