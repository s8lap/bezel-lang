//! case: s12_7_9904
//! doc: spec
//! section: 12.7
//! title: a user record named Guid tested against DateTime is rejected
//! rule: Against a value type other than its own or its own nullable form that is not
//!   a type parameter, a concrete value-typed operand is likewise a compile error
//! cites: 12.7
//! expect: reject
//! diagnostic: value-typed operand
//! issue: 10738
//! notes: The operand is a concrete value-typed record whose own type is the module's
//!   Guid; DateTime is another value type, so it is a compile error whatever the
//!   stdlib Guid is. Accepting twin: s12_7_9903.
module M;
public record Guid(x: int);
public class Program
  public static method Main(): int
    var g := new Guid(1);
    Console.WriteLine(g is DateTime);
    return 0;
  end Main;
end Program;
