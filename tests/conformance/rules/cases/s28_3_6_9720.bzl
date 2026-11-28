//! case: s28_3_6_9720
//! doc: spec
//! section: 28.3.6
//! title: null is an admitted return under a nullable unmarked IEnumerable return
//! rule: and `null` under a nullable declared type
//! cites: 28.3.6, 28.3.5
//! expect: run
//! stdout: 0
//! notes: Harvested from the #9783 review (r43-rev-c231-9783, probe s7). Clause 5 admits `null` under a
//!   nullable declared type; the call is read back and compared with null on every pass.
module Conf;

public class Program
  public static method N(): IEnumerable<int>? => null;

  public static method Main(): int
    var bad := 0;
    for var i in 0 ..< 200 do
      if N() <> null then bad += 1; end if;
    end for;
    Console.WriteLine(bad);
    return 0;
  end Main;
end Program;
