//! case: s12_7_9901
//! doc: spec
//! section: 12.7
//! title: a type test naming a Guid operand's own type is admitted, over Guid and over
//!   Guid?
//! rule: A test naming the operand's own type is admitted: statically true (for `as`,
//!   the value wrapped as `T?`), or, over the nullable form, the null test.
//! cites: 12.7, 17.4
//! expect: run
//! output: True
//!   True
//!   False
//!   True
//! issue: 10738
//! notes: g is Guid is statically true; h is Guid over the non-null nullable form is
//!   the null test, true; g is not Guid is false; g as Guid wraps the value as
//!   Guid?, non-null. (The "g is Guid?" spelling is left out: the spec names the
//!   own type and own nullable form as admitted but states the answer only for
//!   the own type.)
module M;

public class Program
  public static method Main(): int
    var g := Guid.NewGuid();
    var h: Guid? := g;
    Console.WriteLine(g is Guid);
    Console.WriteLine(h is Guid);
    Console.WriteLine(g is not Guid);
    var q := g as Guid;
    Console.WriteLine(q <> null);
    return 0;
  end Main;
end Program;
