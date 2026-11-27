//! case: s28_9_9703
//! doc: spec
//! section: 28.9
//! title: a nullable function value joined from array slots by an if expression survives Clear
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9, 20
//! expect: run
//! stdout: 500
//! notes: Harvested from the #9640 review (r43-c154-9640,
//!   corpus-candidates/if_elem_join_read_after_clear.bzl). g takes one of two function values read
//!   from the array slots through an `if` expression, then the array is cleared. A function value is
//!   a runtime-managed value, not a borrow of its slot (28.9), so g stays callable: even i read
//!   arr[0] (the 2-lambda), odd i read arr[1] (the 3-lambda), 100 * 2 + 100 * 3 = 500.
module Conf;

public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0 ..< 200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var g := (if i mod 2 = 0 then arr[0] else arr[1]);
      arr.Clear();
      acc := acc + g!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
