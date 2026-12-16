//! case: s12_7_9903
//! doc: spec
//! section: 12.7
//! title: a user record named Guid tested against its own type is admitted
//! rule: A test naming the operand's own type is admitted: statically true (for `as`,
//!   the value wrapped as `T?`), or, over the nullable form, the null test.
//! cites: 12.7, 2.3
//! expect: run
//! stdout: True
//! issue: 10738
//! notes: The module's own record Guid shadows the always-available Guid (§2.3), the
//!   operand's type is that record, and the test names it: statically true.
//!   Accepting twin of s12_7_9904.
module M;
public record Guid(x: int);
public class Program
  public static method Main(): int
    var g := new Guid(1);
    Console.WriteLine(g is Guid);
    return 0;
  end Main;
end Program;
