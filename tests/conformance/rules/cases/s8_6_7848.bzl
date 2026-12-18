//! case: s8_6_7848
//! doc: spec
//! section: 8.6
//! title: three static readonly slots of int, Object and double each hold their own value
//! rule: When a value type is used where `Object` (or an interface implemented by the value type) is
//!   expected, the value is boxed: a heap-allocated wrapper holds the value.
//! cites: 8.6, 22.13
//! expect: run
//! output: 7
//!   12345
//!   1.5
//! notes: Harvested from rev-m44 (#10777): three statics in textual order, the Object one boxed beside two
//!   that fold into their own slots.
module Conf;

public class Program
  private static readonly _i: int := 7;
  private static readonly _o: Object := 12345;
  private static readonly _d: double := 1.5;

  public static method Main(): int
    Console.WriteLine(Program._i);
    Console.WriteLine(Program._o.ToString());
    Console.WriteLine(Program._d);
    return 0;
  end Main;
end Program;
