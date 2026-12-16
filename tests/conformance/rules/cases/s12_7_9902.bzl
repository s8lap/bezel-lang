//! case: s12_7_9902
//! doc: spec
//! section: 12.7
//! title: the own type spelled through a type alias is the operand's own type
//! rule: A test naming the operand's own type is admitted: statically true (for `as`,
//!   the value wrapped as `T?`), or, over the nullable form, the null test.
//! cites: 12.7, 27.8
//! expect: run
//! output: True
//!   True
//!   True
//!   True
//! issue: 10738
//! notes: A type alias is a pure synonym that creates no new type (§27.8), so Id and
//!   Guid, Stamp and DateTime name the same types; each of the four tests names
//!   the operand's own type and is statically true.
module M;
type Id := Guid;
type Stamp := DateTime;
public class Program
  public static method Main(): int
    var g: Id := Guid.NewGuid();
    Console.WriteLine(g is Guid);
    Console.WriteLine(g is Id);
    var d: Stamp := DateTime.Now;
    Console.WriteLine(d is DateTime);
    Console.WriteLine(d is Stamp);
    return 0;
  end Main;
end Program;
