//! case: s27_3_9820
//! doc: spec
//! section: 27.3
//! title: a lambda literal at a `() -> int?` indexer parameter returns its int body as an int?
//! rule: its inferred return type must equal the target's return slot or implicitly convert to it
//! cites: 27.3, 5.1, 23.4
//! expect: run
//! output: 256
//!   -1
//!   512
//!   1024
//! notes: Harvested from the #9264 review (r43-rev-m137-9264, p1_get_null). The getter reads the closure's result as an int?; `int` converts implicitly to `int?` (5.1), so each lambda literal's value reaches the getter unchanged: 256, then the null result takes the getter's `-1` arm, then the captured 512, then the closure local's 1024. Line 4 is the unchanged named-closure path. A miscompiled index argument reads the int as if it had the int? layout and prints another number.
module Conf;

public class C
  public property this[f: () -> int?]: int
    get => do
      var s := f();
      if s <> null then
        return s!;
      end if;
      return -1;
    end;
  end;

  public constructor()
  end constructor;
end C;

public class Program
  public static method Main()
    using var c := new C();
    Console.WriteLine(c[lambda() => 256]);
    Console.WriteLine(c[lambda(): int? => null]);
    var cap := 512;
    Console.WriteLine(c[lambda() => cap]);
    var cl: () -> int? := lambda() => 1024;
    Console.WriteLine(c[cl]);
  end Main;
end Program;
