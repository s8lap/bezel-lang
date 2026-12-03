//! case: s14_2_5303
//! doc: spec
//! section: 14.2
//! title: a function type satisfies a class bound
//! rule: Non-nullable reference types only — classes (including `Array<T>`,
//!   `OwningArray<T>`, and other heap collection types), interfaces, `string`,
//!   function types.
//! cites: 14.1
//! expect: run
//! output: 1
//! issue: 10149
//! notes: The `class` bound row lists function types. Admitted on the base and tip.
module M;
public class Util
  public static method Pick<T>(x: int): int where T: class
    return x;
  end Pick;
end Util;
public class Program
  public static method Main()
    Console.WriteLine(Util.Pick<(int) -> int>(1));
  end Main;
end Program;
