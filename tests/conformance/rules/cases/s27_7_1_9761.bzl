//! case: s27_7_1_9761
//! doc: spec
//! section: 27.7.1
//! title: case joins compared with = and <> against the closure they may select
//! rule: equals only itself — reference equality on the closure instance
//! cites: 27.7.1, 19.2, 28.9
//! expect: run
//! stdout: 7800
//! notes: Pins #9639 (fix 3f758fb80), reviewer probe p06. Every closure is a runtime-managed value
//!   released exactly once (28.9); the printed total is the arm selection hand-computed below.
module Conf;

public class Program
  public static method Main()
    var acc := 0;
    for var i in 0 ..< 200 do
      using var arr := new Array<() -> int>();
      arr.Add(lambda() => 2);
      var f: () -> int := lambda() => 5;
      if (case i mod 2 of 0 => f, _ => lambda() => 3) = f then
        acc := acc + 1;
      end if;
      if (case i mod 2 of 0 => arr[0], _ => lambda() => 3) <> arr[0] then
        acc := acc + 10;
      end if;
      if f = (case i mod 3 of 0 => f, _ => lambda() => 3) then
        acc := acc + 100;
      end if;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
