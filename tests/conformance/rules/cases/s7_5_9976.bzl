//! case: s7_5_9976
//! doc: spec
//! section: 7.5
//! title: a ?. read of Message through an Exception-bound type parameter is not a non-nullable
//!   string
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access. The result type is
//!   always nullable
//! cites: 7.5, 7.1, 31.4
//! expect: reject
//! diagnostic: nullable
//! notes: The result type of e?.Message is always nullable (string?), so it does not initialize a
//!   non-nullable string local, even though the bound makes Message a string. The accepting twin (a
//!   string? local) is the next case.
module Conf;
// trace: e?.Message has type string? (7.5), and string? does not convert to string (7.1)

public class Program
  static method Bad<T>(e: T?): string where T: Exception
    var s: string := e?.Message;
    return s;
  end Bad;

  public static method Main()
  end Main;
end Program;
