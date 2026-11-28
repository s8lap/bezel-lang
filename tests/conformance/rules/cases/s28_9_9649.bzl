//! case: s28_9_9649
//! doc: spec
//! section: 28.9
//! title: a static block getter returning a string local under a branch reads the right value
//! rule: a getter never transfers a reclamation obligation to its reader
//! cites: 28.9, 23.3
//! expect: run
//! stdout: 400
//! issue: 9728
//! notes: Harvested from the #9728 review (r43-rev-c192-9728, probe static_branch). A block-bodied getter (`get => do ... end`) is
//!   semantically the same as `get => e` at every read site (28.9 accessor faces, 23.3): the reader gets a lend and the
//!   getter's own string locals are the getter's to reclaim. The value is summed over 200 reads; the release half
//!   needs the sanitizer leg the corpus runner lacks (see l2_1_9702), so this pins the observable half.
module Conf;

public class P
  public static property Name: string
    get => do
      var s := "k" + (3).ToString();
      var u := s + "x";
      if s.Length = 2 then
        return s;
      end if;
      return u;
    end;
  end Name;

  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      total := total + P.Name.Length;
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end P;
