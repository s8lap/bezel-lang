//! case: s28_9_9705
//! doc: spec
//! section: 28.9
//! title: a function value joined from array slots by a nested if expression survives Clear
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9, 20
//! expect: run
//! stdout: 550
//! notes: Harvested from the #9640 review (r43-c154-9640,
//!   corpus-candidates/if_nested_elem_join_read_after_clear.bzl). The join nests: for even i, i mod 4
//!   = 0 picks arr[0] (the 2-lambda, 50 rounds) and otherwise arr[1] (the 3-lambda, 50 rounds); odd i
//!   picks arr[1] (100 rounds). 50 * 2 + 150 * 3 = 550.
module Conf;

public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0 ..< 200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var g := (if i mod 2 = 0 then (if i mod 4 = 0 then arr[0] else arr[1]) else arr[1]);
      arr.Clear();
      acc := acc + g!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
