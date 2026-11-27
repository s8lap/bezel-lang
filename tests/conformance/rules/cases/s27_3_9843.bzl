//! case: s27_3_9843
//! doc: spec
//! section: 27.3
//! title: a lambda body converts to a nullable int slot and to a wider integer slot
//! rule: the body is typed, and its inferred return type must equal the target's return slot or
//!   implicitly convert to it
//! cites: 27.3, 5.1
//! expect: run
//! output: 5
//!   7
//!   6
//! notes: Harvested from the #9622 review (r43-rev-c134-9622, h4_int_to_nullable_int). int converts to
//!   int? and widens to long (5.1), at an expression-bodied method return, a block return and a
//!   declared local, printing 5, 7 and 6.
module Conf;

public class Program
  static method Mk(): () -> int? => lambda() => 5;
  static method Mk2(k: int): () -> long
    return lambda() => k;
  end Mk2;

  public static method Main()
    var r := Mk()();
    if r <> null then Console.WriteLine(r!); end;
    Console.WriteLine(Mk2(7)());
    var f: () -> int? := lambda() => 6;
    var q := f();
    if q <> null then Console.WriteLine(q!); end;
  end Main;
end Program;
