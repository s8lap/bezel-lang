//! case: s17_8_9816
//! doc: spec
//! section: 17.8
//! title: ref c!.F over a nullable record local is rejected: c! is a value, not a location
//! rule: Over a value type, `x!` is therefore a value, not a location: for a nullable value-typed `c`,
//!   `c!.F` is not assignable, and `ref c!.F` or `out c!.F` is a compile error … Copy the value out
//!   instead (`var p: B := c!; Mut(ref p.F); c := p;`)
//! cites: 7.4, 22.3
//! expect: reject
//! diagnostic: location
//! issue: 10760
//! notes: The #10760 repro (v0.362 clarification, ruled 2026-12-16). Its admitting twin is s17_8_9817,
//!   the copy-out spelling.
module Conf;

public record B1
  public F: (int) -> int := lambda(x: int) => x + 1;
end B1;

public class Program
  public static method Mut(ref f: (int) -> int)
    f := lambda(x: int) => x + 5;
  end Mut;

  public static method Main()
    var c: B1? := new B1();
    Mut(ref c!.F);
    Console.WriteLine(c!.F(1));
  end Main;
end Program;
