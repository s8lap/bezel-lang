//! case: s28_9_9702
//! doc: spec
//! section: 28.9
//! title: a function value held in an outer local survives a throw out of the try block that declared it
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9
//! expect: run
//! stdout: 799
//! notes: Harvested from the #9621 review (r43-rev-c145-9621, probe p09_throw_after_keep). Each try block
//!   binds g to the 1-lambda and copies it to the outer b; on even i it throws
//!   InvalidOperationException and the handler calls b, on odd i it overwrites g and adds 5. The
//!   prelude calls b from the previous round when non-null. Even i (100): handler 1, plus prelude 1
//!   except at i = 0 = 199. Odd i (100): prelude 1 + 5 = 6 each = 600. Total 799.
module Conf;

public class Program
  public static method Main(): int
    var acc := 0;
    var b: (() -> int)? := null;
    for var i in 0 ..< 200 do
      if b <> null then
        acc := acc + b!();
      end if;
      try
        var g: (() -> int)? := lambda() => 1;
        b := g;
        if i mod 2 = 0 then
          throw new InvalidOperationException("boom");
        end if;
        g := lambda() => 5;
        acc := acc + g!();
      catch
        InvalidOperationException => do acc := acc + b!(); end,
      end try;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
