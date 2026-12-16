//! case: s7_5_6106
//! doc: spec
//! section: 7.5
//! title: The ?. spelling at a nullable generic record receiver with a concrete written type argument
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 26.5, 14.1, 14.5
//! expect: run
//! stdout: s
//! notes: From the rev-m10 review (r47-m10-nullcond-record). The ADMITTING TWIN of
//!   s7_5_10651a: the same generic method and the same receiver shape, but the written type
//!   argument is CONCRETE (`Pick<string>`), which neither the caller's nor the value type's
//!   parameter map can change. The receiver is present, so the access performs (7.5) and the
//!   result is the member's value lifted to nullable. A fix that resolved the written type
//!   argument in the wrong scope would break this case too - it must keep printing s.
module Conf;

public record R<V>(tag: V)
  public method Pick<U>(u: U): U
    return u;
  end Pick;
end R;

public class Prog
  static method D(e: R<int>?, u: string): string?
    return e?.Pick<string>(u);
  end D;
  public static method Main()
    Console.WriteLine(D(new R<int>(1), "s") ?? "N");
  end Main;
end Prog;
