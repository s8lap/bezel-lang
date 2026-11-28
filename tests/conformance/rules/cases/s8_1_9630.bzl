//! case: s8_1_9630
//! doc: spec
//! section: 8.1
//! title: ToString through an ISerializer-typed variable dispatches and renders a non-empty name
//! rule: `Object` is the universal root. Every type derives from it
//! cites: 8.1, 8.5, 28.9
//! expect: run
//! stdout: 200
//! issue: 9775
//! notes: Harvested from the #9775 review (r43-rev-c215-9775, probe p4_iface). 8.1: every type, interfaces
//!   included, derives from Object, so an interface-typed value has ToString; the runtime class is
//!   BinarySerializer, which declares none (stdlib 2.15), so the 8.5 class default applies and is non-
//!   empty. Trace: 200 passes print 200.
module Conf;

import System.Serialization;

public class Program
  public static method Main()
    var i := 0;
    var ok := 0;
    while i < 200 do
      using var bs := new BinarySerializer();
      var si: ISerializer := bs;
      var s := si.ToString();
      if s.Length > 0 then
        ok := ok + 1;
      end if;
      i := i + 1;
    end while;
    Console.WriteLine(ok);
  end Main;
end Program;
