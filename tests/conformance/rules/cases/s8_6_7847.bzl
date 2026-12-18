//! case: s8_6_7847
//! doc: spec
//! section: 8.6
//! title: a static readonly Object initialised from another static readonly int boxes the int read
//! rule: When a value type is used where `Object` (or an interface implemented by the value type) is
//!   expected, the value is boxed: a heap-allocated wrapper holds the value.
//! cites: 8.6, 22.13
//! expect: run
//! stdout: 7
//! notes: Harvested from rev-m44 (#10777): the initialiser reads another static, so the boxing cannot be a
//!   compile-time constant.
module Conf;

public class Program
  private static readonly _other: int := 7;
  private static readonly _o: Object := Program._other;

  public static method Main(): int
    Console.WriteLine(Program._o.ToString());
    return 0;
  end Main;
end Program;
