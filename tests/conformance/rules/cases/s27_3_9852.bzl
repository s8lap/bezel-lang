//! case: s27_3_9852
//! doc: spec
//! section: 27.3
//! title: a lambda body converts to the return slot after an explicit type-argument list substitutes it
//! rule: its inferred return type must equal the target's return slot or implicitly convert to it
//! cites: 27.3, 14.5, 5.1
//! expect: run
//! output: 6
//!   z
//! issue: 10094
//! notes: Harvested by R44 h09 from the m62b review probe; verdict traced from the cited sentence.
module Conf;
// trace: App<int>(lambda() => 3): V := int, body int. Mk<long>(lambda() => lambda() => 3): V := long, the innermost int body widens to long; a + b = 3 + 3 = 6. c: Mk infers V = string from the body "z". Output 6, z.

public class Program
  public static method App<V>(f: () -> V): V => f();
  public static method Mk<V>(f: () -> () -> V): V => f()();
  public static method Main()
    var a: int := App<int>(lambda() => 3);
    var b: long := Mk<long>(lambda() => lambda() => 3);
    var c: string := Mk(lambda() => lambda() => "z");
    Console.WriteLine(a + b);
    Console.WriteLine(c);
  end Main;
end Program;
