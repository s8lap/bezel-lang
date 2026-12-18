//! case: s8_6_7846
//! doc: spec
//! section: 8.6
//! title: a static readonly Object initialised from a float literal holds a box that renders the value
//! rule: When a value type is used where `Object` (or an interface implemented by the value type) is
//!   expected, the value is boxed: a heap-allocated wrapper holds the value.
//! cites: 8.6, 22.13, 8.5
//! expect: run
//! stdout: 1.5
//! notes: Harvested from rev-m44 (#10777): the float arm of the same static-initialiser boxing.
module Conf;

public class Program
  private static readonly _o: Object := 1.5f;

  public static method Main(): int
    Console.WriteLine(Program._o.ToString());
    return 0;
  end Main;
end Program;
