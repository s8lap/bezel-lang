//! case: s15_4_5303
//! doc: spec
//! section: 15.4
//! title: a return literal at an owned Array<int?> target reads back its elements and the null
//! rule: `return [1, 2, 3]` is admitted when the enclosing method's return type
//!   determines the target type
//! cites: 15.1
//! expect: run
//! output: 3 1 -1 3
//! issue: 10215
//! notes: Heap-collection target: Count 3, then 1, `null ?? -1` = -1, 3.
module M;
public class Program
  public static method RF(): owned Array<int?>
    return [1, null, 3];
  end RF;
  public static method Main(): int
    var v := RF();
    Console.WriteLine($"{v.Count} {v[0] ?? -1} {v[1] ?? -1} {v[2] ?? -1}");
    return 0;
  end Main;
end Program;
