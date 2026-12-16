//! case: s12_7_9905
//! doc: spec
//! section: 12.7
//! title: an enum operand tested against DateTime is rejected while its own enum type
//!   is admitted
//! rule: Against a value type other than its own or its own nullable form that is not
//!   a type parameter, a concrete value-typed operand is likewise a compile error
//! cites: 12.7
//! expect: reject
//! diagnostic: value-typed operand
//! issue: 10738
//! notes: Line one tests k against DayOfWeek, its own type, and is admitted; only k is
//!   DateTime names another value type. An enum is a value-typed operand (§12.7:
//!   a primitive, record, enum, choice, inline array, or the unit type).
module M;

public class Program
  public static method Main(): int
    var k := DayOfWeek.Monday;
    Console.WriteLine(k is DayOfWeek);
    Console.WriteLine(k is DateTime);
    return 0;
  end Main;
end Program;
