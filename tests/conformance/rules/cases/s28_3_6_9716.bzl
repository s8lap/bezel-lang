//! case: s28_3_6_9716
//! doc: spec
//! section: 28.3.6
//! title: the spec's Feed example admits the property, concrete-collection, iterator and forwarded-call
//!   forms
//! rule: every return path of a non-`async`, non-iterator method or lambda with such a return type must
//!   supply a fresh or owned frame (an `async` or iterator body does so by construction)
//! cites: 28.3.6, 28.3.5
//! expect: run
//! stdout: 0
//! notes: Harvested from the #9783 review (r43-rev-c231-9783, probe a01). The admitted members of the
//!   spec's example (property Lines, Backing(): Array<string>, iterator Numbers(), forwarded
//!   Again()), looped 200x with a counter of wrong answers. Admitting twin of s28_3_6_9711, which
//!   holds the one `error (clause 6)` member.
module Conf;

public class Feed
  private owned _lines: Array<string> := new Array<string>();

  public constructor()
    _lines.Add("a");
    _lines.Add("bb");
  end constructor;

  public property Lines: IEnumerable<string> => _lines;

  public method Backing(): Array<string> => _lines;

  public method Numbers(): IEnumerable<int>
    yield return 1;
    yield return 2;
  end Numbers;

  public method Again(): IEnumerable<int> => Numbers();
end Feed;

public class Program
  public static method Main(): int
    var bad := 0;
    for var i in 0 ..< 200 do
      using var f := new Feed();
      var n := 0;
      for var s in f.Lines do n += s.Length; end for;
      if n <> 3 then bad += 1; end if;
      if f.Backing().Count <> 2 then bad += 1; end if;
      var t := 0;
      for var v in f.Numbers() do t += v; end for;
      for var v in f.Again() do t += v; end for;
      if t <> 6 then bad += 1; end if;
    end for;
    Console.WriteLine(bad);
    return 0;
  end Main;
end Program;
