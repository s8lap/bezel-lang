//! case: l4_11_9902
//! doc: stdlib
//! section: 4.11
//! title: Queue<string>.Contains compares strings by content
//! rule: The members that compare an argument with stored elements by `Equals` are
//!   the equality search
//! cites: 4, 4.11
//! expect: run
//! stdout: 200
//! issue: 10733
//! notes: Per iteration beta is present (+1) and gamma absent (+0); string equality is
//!   content equality (§3 type kinds, §4.6).
module M;
import System;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var q := new Queue<string>();
      q.Enqueue("alpha");
      q.Enqueue("beta");
      var b := q.Contains("beta");
      if b then t := t + 1; end if;
      var c := q.Contains("gamma");
      if c then t := t + 1; end if;
      q.Clear();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
