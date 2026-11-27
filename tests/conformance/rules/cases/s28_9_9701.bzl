//! case: s28_9_9701
//! doc: spec
//! section: 28.9
//! title: a function value held in an outer local survives a labeled break out of the loop that declared it
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9
//! expect: run
//! stdout: 1400
//! notes: Harvested from the #9621 review (r43-rev-c145-9621, probe p08_inner_decl_labeled_break_outer).
//!   Per outer round: i = 0, j = 0 binds g to the 2-lambda, copies it to b, then overwrites g and
//!   adds 5; j = 1 declares a fresh g (the 2-lambda), copies it to b and breaks out of both loops.
//!   The 2-lambda held by b outlives the scope that declared g and is called after the break: 5 + 2 =
//!   7 per round, 200 rounds = 1400.
module Conf;

public class Program
  public static method Main(): int
    var acc := 0;
    var b: (() -> int)? := null;
    for var r in 0 ..< 200 do
      outer: for var i in 0 ..< 3 do
        for var j in 0 ..< 3 do
          var g: (() -> int)? := lambda() => 2;
          b := g;
          if j = 1 then
            break outer;
          end if;
          g := lambda() => 5;
          acc := acc + g!();
        end for;
      end outer;
      acc := acc + b!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
