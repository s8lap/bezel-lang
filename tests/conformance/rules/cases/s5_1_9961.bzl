//! case: s5_1_9961
//! doc: spec
//! section: 5.1
//! title: a nested lambda body of type long is rejected at the inner int return slot
//! rule: `int` | `long`, `float`, `double`, `decimal`
//! cites: 5.1, 27.3
//! expect: reject
//! diagnostic: not implicitly convertible
//! issue: 10129
//! notes: Harvested from the #10129 review (rev-m77). The must-reject twin on the numeric arm.
module Conf;
// trace: 5.1 lists int widening to long, not long narrowing to int; a long variable does not convert implicitly to the inner int slot, so the nested literal is rejected.

public class Program
  public static method Main()
    var l: long := 5L;
    var i: () -> () -> int := lambda() => lambda() => l;
    Console.WriteLine(i()());
  end Main;
end Program;
