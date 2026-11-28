//! case: s8_3_9694
//! doc: spec
//! section: 8.3
//! title: an owned-returning call result passed to Equals compares False, looped 100 times
//! rule: | Class | Reference equality | Identity-based |
//! cites: 8.3, 28.3, 28.8
//! expect: run
//! stdout: 200
//! issue: 9793
//! notes: Harvested from the #9793 review (r43-rev-c228-9793, probe p05_ownedcall). The call result is a fresh
//!   owned object, distinct from the bound receiver, so Equals is False for both handle types. LEAK-ONLY
//!   NOTE: the stdout is the same before the fix; the leak is pinned in the gtest suite.
module Conf;

import System.Serialization;

public class Factory
  public static method MakeB(): owned BinarySerializer
    return new BinarySerializer();
  end MakeB;

  public static method MakeJ(): owned JsonSerializer
    return new JsonSerializer();
  end MakeJ;
end Factory;

public class Program
  public static method Main()
    var i := 0;
    var n := 0;
    while i < 100 do
      using var b := new BinarySerializer();
      if not b.Equals(Factory.MakeB()) then n := n + 1; end if;
      if not b.Equals(Factory.MakeJ()) then n := n + 1; end if;
      i := i + 1;
    end while;
    Console.WriteLine(n);
  end Main;
end Program;
