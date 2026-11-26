//! case: s27_3_9821
//! doc: spec
//! section: 27.3
//! title: a lambda literal at a `() -> int?` indexer parameter converts its int body in a compound assignment
//! rule: its inferred return type must equal the target's return slot or implicitly convert to it
//! cites: 27.3, 5.1, 23.4
//! expect: run
//! output: 513
//!   513
//! notes: Harvested from the #9264 review (r43-rev-m137-9264, p2b_compound). The setter stores `s! + value` where `s` is what the closure returned. `c[f] += 1` reads the getter (256), then sets 257, so the stored value is 256 + 257 = 513. The plain `:=` of 1 gives 257, and the following `+= 1` reads 256, then sets 257, so 256 + 257 = 513 again. A closure whose int body is read with the wrong layout takes the setter's null arm and stores -5 instead.
module Conf;

public class C
  private _last: int := 0;

  public property this[f: () -> int?]: int
    get => do
      var s := f();
      if s <> null then
        return s!;
      end if;
      return -1;
    end;
    set => do
      var s := f();
      if s <> null then
        _last := s! + value;
      else
        _last := -5;
      end if;
    end;
  end;

  public method Last(): int => _last;

  public constructor()
  end constructor;
end C;

public class Program
  public static method Main()
    using var c := new C();
    c[lambda() => 256] += 1;
    Console.WriteLine(c.Last());
    c[lambda() => 256] := 1;
    c[lambda() => 256] += 1;
    Console.WriteLine(c.Last());
  end Main;
end Program;
