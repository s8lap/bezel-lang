//! case: s14_2_5304
//! doc: spec
//! section: 14.2
//! title: an inline array satisfies a value bound
//! rule: Non-nullable value types — records, enums, choices (§35), primitives,
//!   inline arrays (all forms), the unit type.
//! cites: 14.1
//! expect: run
//! output: 1
//! issue: 10149
//! notes: The `value` bound row lists inline arrays (all forms). Admitted on the
//!   base and tip.
module M;
public class Util
  public static method Pick<T>(x: int): int where T: value
    return x;
  end Pick;
end Util;
public class Program
  public static method Main()
    Console.WriteLine(Util.Pick<[2]int>(1));
  end Main;
end Program;
