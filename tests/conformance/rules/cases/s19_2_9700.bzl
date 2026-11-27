//! case: s19_2_9700
//! doc: spec
//! section: 19.2
//! title: a function value selected from array slots by a case expression survives Clear
//! rule: In expression position, the ownership of the `case` result follows the arm-meet rule of
//! cites: 19.2, 28.9
//! expect: run
//! stdout: 500
//! notes: Harvested from the #9640 review (r43-c154-9640,
//!   corpus-candidates/case_elem_join_read_after_clear.bzl). The `case` expression selects arr[0] or
//!   arr[1] by i mod 2 and follows the same ownership rule as an `if` expression; the selected
//!   function value is runtime-managed (28.9) and stays callable after the array is cleared: 100 * 2
//!   + 100 * 3 = 500.
module Conf;

public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0 ..< 200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var g := (case i mod 2 of 0 => arr[0], _ => arr[1]);
      arr.Clear();
      acc := acc + g!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
