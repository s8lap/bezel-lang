//! case: s15_4_5302
//! doc: spec
//! section: 15.4
//! title: a return literal of a non-nullable inline array keeps its element values
//! rule: `return [1, 2, 3]` is admitted when the enclosing method's return type
//!   determines the target type
//! cites: 15.1
//! expect: run
//! output: 4 5 6 xy
//! issue: 10215
//! notes: Control for the nullable inline-array return: [4, 5, 6] and ["x", "y"]
//!   read back as written.
module M;
public class Program
  public static method RF(): [3]int
    return [4, 5, 6];
  end RF;
  public static method RS(): [2]string
    return ["x", "y"];
  end RS;
  public static method Main(): int
    var v := RF();
    var s := RS();
    Console.WriteLine($"{v[0]} {v[1]} {v[2]} {s[0]}{s[1]}");
    return 0;
  end Main;
end Program;
