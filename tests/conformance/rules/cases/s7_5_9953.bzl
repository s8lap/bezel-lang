//! case: s7_5_9953
//! doc: spec
//! section: 7.5
//! title: a null-conditional method reference compared with null is null exactly when the receiver is null
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 8.4, 27.6
//! expect: run
//! stdout: 100100
//! notes: Harvested from the #9602 review (r43-rev-c125-9602, iso3/g3_discard). The reference is only compared
//!   with null and never called. The receiver is null for the 100 odd i, so `hn?.M = null` holds and adds 1
//!   each: 100. For the 100 even i the reference is non-null, so `hn?.M <> null` holds and adds 1000
//!   each: 100000. Total 100100.
module Conf;

public class Hx
  public method M(i: int): int => i + 5;
end Hx;

public class Program
  public static method Main(): int
    var c := 0;
    for var i in 0 ..< 200 do
      using var h := new Hx();
      var hn: Hx? := null;
      if i mod 2 = 0 then hn := h; end if;
      if hn?.M = null then c := c + 1; end if;
      if hn?.M <> null then c := c + 1000; end if;
    end for;
    Console.WriteLine(c);
    return 0;
  end Main;
end Program;
