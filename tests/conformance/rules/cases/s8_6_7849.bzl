//! case: s8_6_7849
//! doc: spec
//! section: 8.6
//! title: a generic class's static readonly Object from an int literal holds a box at each
//!   instantiation
//! rule: When a value type is used where `Object` (or an interface implemented by the value type) is
//!   expected, the value is boxed: a heap-allocated wrapper holds the value.
//! cites: 8.6, 22.13, 14.1
//! expect: run
//! stdout: 12345
//! notes: Harvested from rev-m44 (#10777): the generic static; the instantiation G<int, string> reads its
//!   own boxed static.
module Conf;

public class G<T, U>
  public static readonly O: Object := 12345;
end G;

public class Program
  public static method Main(): int
    Console.WriteLine(G<int, string>.O.ToString());
    return 0;
  end Main;
end Program;
