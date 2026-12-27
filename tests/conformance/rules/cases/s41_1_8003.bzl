//! case: s41_1_8003
//! doc: spec
//! section: 41.1
//! title: a copy of an awaited array of arrays may not be kept
//! rule: what is read from an unbound borrowing-family temporary, directly, through a span or a
//!   `Keys` or `Values` view over it, or through one of its elements, is sourced at the
//!   temporary where both of these hold
//! cites: 41.1, 30.5
//! expect: reject
//! diagnostic: temporary
//! issue: 11624
module Conf;

public class Program
  static async method Load(): Task<Array<Array<int>>>
    await Task.Delay(1);
    return [[1, 2], [3]];
  end Load;

  public static async method Main(): Task
    using var a := (await Load()).ToArray();
    Console.WriteLine(a[0].Count);
  end Main;
end Program;
