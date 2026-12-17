//! case: s17_8_9817
//! doc: spec
//! section: 17.8
//! title: the copy-out twin of s17_8_9816: ref p.F on a copy of c!, then c := p, is admitted
//! rule: Over a value type, `x!` is therefore a value, not a location: for a nullable value-typed `c`,
//!   `c!.F` is not assignable, and `ref c!.F` or `out c!.F` is a compile error … Copy the value out
//!   instead (`var p: B := c!; Mut(ref p.F); c := p;`)
//! cites: 7.4, 22.3
//! expect: run
//! stdout: 6
//! issue: 10760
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
    var p: B1 := c!;
    Mut(ref p.F);
    c := p;
    Console.WriteLine(c!.F(1));
  end Main;
end Program;
