//! case: s12_7_9907
//! doc: spec
//! section: 12.7
//! title: a type-parameter carrier tested against a value builtin is decided per
//!   instantiation
//! rule: Where a type parameter stands on either side (above) and at an instantiation
//!   both the operand's type and the target are value types, the test is likewise
//!   decided per instantiation, allocating nothing and never rejected for its
//!   answer: `true` when the substituted types are identical with nullability
//!   stripped from both
//! cites: 12.7, 3.6
//! expect: run
//! output: False
//!   True
//! issue: 10738
//! notes: At T = Guid, v is DateTime names a different value type: false, never
//!   rejected; v is T names the same: true.
module M;
public class Box<T>
  public v: T;
  public constructor(x: T) this.v := x; end constructor;
  public method IsDt(): bool return this.v is DateTime; end IsDt;
  public method IsT(): bool return this.v is T; end IsT;
end Box;
public class Program
  public static method Main(): int
    var b := new Box<Guid>(Guid.NewGuid());
    Console.WriteLine(b.IsDt());
    Console.WriteLine(b.IsT());
    return 0;
  end Main;
end Program;
