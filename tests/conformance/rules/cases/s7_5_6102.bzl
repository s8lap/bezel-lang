//! case: s7_5_6102
//! doc: spec
//! section: 7.5
//! title: The ?. spelling performs a method call at a non-nullable type-parameter receiver bound to a record
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 26.5, 14.1, 14.2, 9.2
//! expect: run
//! stdout: q
//! notes: From the #10628 lane (r47-m10-nullcond-record). Inside a generic body the type parameter
//!   STANDS FOR the concrete type the instantiation binds it to (14.1), so the receiver here IS a
//!   record at E := R<string>, and the member is dispatched statically to the value type's own
//!   member (9.2: the value kinds are implicitly sealed). The receiver is NOT nullable, so the
//!   access always performs (7.5). The `.` spelling of the same member on the same receiver
//!   performs the access too (26.5 rule 2).
module Conf;

public interface IGet<T>
  method Get(x: T): T;
end IGet;

public record R<T>(tag: T): IGet<T>
  public method Get(x: T): T
    return x;
  end Get;
end R;

public class Prog
  static method DN<E>(e: E): string? where E: IGet<string>
    return e?.Get("q");
  end DN;
  public static method Main()
    var r := new R<string>("!");
    var a := DN<R<string>>(r);
    Console.WriteLine(a ?? "-");
  end Main;
end Prog;
