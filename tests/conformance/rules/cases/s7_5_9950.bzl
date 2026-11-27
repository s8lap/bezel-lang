//! case: s7_5_9950
//! doc: spec
//! section: 7.5
//! title: a null-conditional method reference bound to a nullable function local is null for a null receiver
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 7.7, 27.6
//! expect: run
//! stdout: 20500
//! notes: Harvested from the #9602 review (r43-rev-c125-9602, iso2/a2_bind_typed). `hn?.M` is a reference to
//!   the instance method M bound to `hn`'s object when `hn` is non-null, else null (7.5, 27.6). `q ?? dflt`
//!   (7.7) is then M's reference or the fallback G. Trace over i = 0..199: even i has a non-null receiver and
//!   adds i + 5 (sum of even i = 9900, plus 5 * 100 = 10400); odd i has a null receiver and adds G(i) = i + 1
//!   (sum of odd i = 10000, plus 100 = 10100). Total 20500.
module Conf;

public class Hx
  public method M(i: int): int => i + 5;
end Hx;

public class Program
  static method G(i: int): int => i + 1;

  public static method Main(): int
    var sum := 0;
    var dflt: (int) -> int := Program.G;
    for var i in 0 ..< 200 do
      using var h := new Hx();
      var hn: Hx? := null;
      if i mod 2 = 0 then hn := h; end if;
      var q: ((int) -> int)? := hn?.M;
      var g := q ?? dflt;
      sum := sum + g(i);
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
