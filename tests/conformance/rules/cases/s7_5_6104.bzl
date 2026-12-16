//! case: s7_5_6104
//! doc: spec
//! section: 7.5
//! title: The ?. spelling performs a method call at a NON-NULLABLE CHOICE receiver
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 26.5, 26.1, 9.4
//! expect: run
//! stdout: 7
//! notes: From the rev-m10 review (r47-m10-nullcond-record). The CHOICE receiver is the SAME
//!   shape as the record receiver of #10628 - a VALUE, and its member takes `this` as the
//!   ADDRESS of the by-value receiver (26.1 / CG29), while `this` binds a borrow of the
//!   receiver value (9.4). The receiver is NOT nullable, so it is never null: the access always
//!   performs and the result is the member's value lifted to nullable (7.5). The `.` spelling of
//!   the same member on the same receiver performs the access too (26.5 rule 2): it prints 7 as
//!   well, so the two spellings of ONE access agree.
module Conf;

public choice C
  One(x: int), Two(y: string);
  public method Idx(): int => 7;
end C;

public class Prog
  public static method Main()
    var c := C.One(1);
    var a := c?.Idx();
    Console.WriteLine(a ?? 0);
  end Main;
end Prog;
