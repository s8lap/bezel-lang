//! case: s28_9_9652
//! doc: spec
//! section: 28.9
//! title: a block indexer getter returning its key parameter reads the right value
//! rule: a getter never transfers a reclamation obligation to its reader
//! cites: 28.9, 23.3
//! expect: run
//! stdout: 400
//! issue: 9728
//! notes: Harvested from the #9728 review (r43-rev-c192-9728, probe indexer_param_lit). A block-bodied getter (`get => do ... end`) is
//!   semantically the same as `get => e` at every read site (28.9 accessor faces, 23.3): the reader gets a lend and the
//!   getter's own string locals are the getter's to reclaim. The value is summed over 200 reads; the release half
//!   needs the sanitizer leg the corpus runner lacks (see l2_1_9702), so this pins the observable half.
//!   Indexer getters follow the same accessor-face rule as property getters (28.9).
module Conf;

public class Table
  public property [key: string]: string
    get => do
      var s := key + "!";
      if s.Length = 0 then
        return "x";
      end if;
      return key;
    end;
  end;
end Table;

public class Program
  public static method Main(): int
    var t := new Table();
    var total := 0;
    for var j in 0 ..< 200 do
      total := total + t["ab"].Length;
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
