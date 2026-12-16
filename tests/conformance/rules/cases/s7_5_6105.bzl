//! case: s7_5_6105
//! doc: spec
//! section: 7.5
//! title: The ?. spelling resolves a generic method's own type argument in the CALLER's scope
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 26.5, 14.1, 14.5
//! expect: run
//! stdout: s
//! notes: From the rev-m10 review (r47-m10-nullcond-record). The method's own type argument
//!   (`Pick<T>`) is WRITTEN in the caller's scope, so it resolves against the caller's
//!   substitution: at the instantiation `D<string>` the type parameter `T` stands for `string`
//!   (14.1 - a generic body is monomorphized per instantiation and the type parameter stands
//!   for the concrete type the instantiation binds it to), so `e?.Pick<T>(u)` returns the
//!   caller's `string`. The receiver is a nullable record, so the access is performed when the
//!   receiver is present (7.5) and the result is the member's value lifted to nullable.
module Conf;

public record R<V>(tag: V)
  public method Pick<U>(u: U): U
    return u;
  end Pick;
end R;

public class Prog
  static method D<T>(e: R<int>?, u: T): T?
    return e?.Pick<T>(u);
  end D;
  public static method Main()
    Console.WriteLine(D<string>(new R<int>(1), "s") ?? "N");
  end Main;
end Prog;
