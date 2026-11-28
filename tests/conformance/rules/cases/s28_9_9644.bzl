//! case: s28_9_9644
//! doc: spec
//! section: 28.9
//! title: a block getter that reassigns a local and returns a fresh string reads the right value
//! rule: a getter never transfers a reclamation obligation to its reader
//! cites: 28.9, 23.3
//! expect: run
//! stdout: 1000
//! issue: 9728
//! notes: Harvested from the #9728 review (r43-rev-c192-9728, probe reassigned_noret). A block-bodied getter (`get => do ... end`) is
//!   semantically the same as `get => e` at every read site (28.9 accessor faces, 23.3): the reader gets a lend and the
//!   getter's own string locals are the getter's to reclaim. The value is summed over 200 reads; the release half
//!   needs the sanitizer leg the corpus runner lacks (see l2_1_9702), so this pins the observable half.
module Conf;

public class Box
  private n: int;
  private _f: string := "init";

  public constructor(x: int) n := x; end constructor;
  public property Name: string
    get => do
      var s := "k" + n.ToString();
      s := s + "x";
      var t := s;
      s := t + "y";
      return "none" + s.Length.ToString();
    end;
  end Name;
end Box;

public class Program
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var b := new Box(j mod 4);
      total := total + b.Name.Length;
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
