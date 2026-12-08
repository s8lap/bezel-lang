//! case: s14_2_5806
//! doc: spec
//! section: 14.2
//! title: a function type satisfies a method bound where T: class
//! rule: Non-nullable reference types only — classes (including `Array<T>`,
//!   `OwningArray<T>`, and other heap collection types), interfaces,
//!   `string`, function types.
//! cites: 14.2
//! expect: run
//! output: 1
//! notes: The `class` row of the bounds table lists function types among the reference
//!   types, and `() -> int` is non-nullable as written, so the call is
//!   admitted.
module Conf;
public class Helpers
  public static method Cls<T>(): int where T: class
    return 1;
  end Cls;
end Helpers;
public class Program
  public static method Main(): int
    Console.WriteLine(Helpers.Cls<() -> int>());
    return 0;
  end Main;
end Program;
