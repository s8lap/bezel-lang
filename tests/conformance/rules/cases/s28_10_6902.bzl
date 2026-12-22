//! case: s28_10_6902
//! doc: spec
//! section: 28.10
//! title: a using var over a chain property read disposes nothing and the chain stays readable
//! rule: at scope end, no `Dispose()` is called, because the value is not owned by this scope.
//! cites: 28.10, 31.4
//! expect: run
//! output: 1
//!   1 cause
//! notes: 200 rounds, so a release of the chain the exception still holds has something to break.
//!   Harvested from the #10013 review; the accepting twin of the Dispose rejection.
module Conf;

public class Program
  public static method Main(): int
    using var cause := new Exception("cause");
    using var e := new Exception("y", cause);
    for var i in 0..<200 do
      using var c := e.CauseChain;
      if i = 0 then Console.WriteLine(c.Count); end if;
    end for;
    Console.WriteLine($"{e.CauseChain.Count} {e.CauseChain[0].Message}");
    return 0;
  end Main;
end Program;
