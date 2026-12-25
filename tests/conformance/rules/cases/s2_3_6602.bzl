//! case: s2_3_6602
//! doc: spec
//! section: 2.3
//! title: the same, for another always-available name
//! rule: every other always-available name may be shadowed by local
//!   declarations under the normal name-resolution rules
//! cites: 2.3, 2.7
//! expect: run
//! stdout: 1.5
module Conf;
// trace: The same for BitConverter: the user's declaration takes the name and the call reaches it, printing 1.5.

public class BitConverter
  public static method Int32BitsToFloat(v: long): double
    return 1.5;
  end Int32BitsToFloat;
end BitConverter;

public class Program
  public static method Main()
    var v: long := 200L;
    Console.WriteLine(BitConverter.Int32BitsToFloat(v));
  end Main;
end Program;
