//! case: s8_3_9693
//! doc: spec
//! section: 8.3
//! title: a fresh serializer handle passed to Equals compares False, looped 100 times
//! rule: | Class | Reference equality | Identity-based |
//! cites: 8.3, 28.3, 28.9
//! expect: run
//! stdout: 400
//! issue: 9793
//! notes: Harvested from the #9793 review (r43-rev-c228-9793, probes p06_cross and p20_stmt). A fresh `new`
//!   handle is a distinct object from a bound receiver, whatever its handle type, so all four Equals
//!   calls are False on every pass. LEAK-ONLY NOTE: this row's stdout is the same with and without the
//!   #9793 fix (the old code leaked the temporary but compared correctly); the leak is pinned by the
//!   gtest suite codegen_equals_temp_handle_9793, which uses runAotChecked.
module Conf;

import System.Serialization;

public class Program
  public static method Main()
    var i := 0;
    var n := 0;
    while i < 100 do
      using var b := new BinarySerializer();
      using var j := new JsonSerializer();
      if not b.Equals(new BinarySerializer()) then n := n + 1; end if;
      if not b.Equals(new JsonSerializer()) then n := n + 1; end if;
      if not j.Equals(new JsonSerializer()) then n := n + 1; end if;
      if not j.Equals(new BinarySerializer()) then n := n + 1; end if;
      i := i + 1;
    end while;
    Console.WriteLine(n);
  end Main;
end Program;
