//! case: s41_1_8003
//! doc: spec
//! section: 41.1
//! title: a copy of an awaited array of arrays may not be kept
//! rule: The result of an `await` whose task is an unbound temporary is read as such a
//!   temporary, because it ends with the task (§30.5).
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
