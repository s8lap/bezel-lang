//! case: s28_9_9930
//! doc: spec
//! section: 28.9
//! title: strings from terminal operators over Dictionary key views survive the dictionary being replaced
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9, 4.8
//! expect: run
//! stdout: gammaalphabetabetagammagamma
//! notes: Harvested from the #9376 review (r43-rev-c100-9376-ff1, probe n17). The keys are alpha, beta, gamma
//!   in insertion order: Max is gamma, Min is alpha, ElementAt(1) of the first three is beta, the Single
//!   key equal to beta is beta, the last of the doubled sequence is gamma, and the fold keeping the last
//!   element gives gamma. The strings are copies of runtime-managed values (28.9) and are read after the
//!   dictionary was replaced.
module Conf;

public class Program
  public static method Main(): int
    var saved := "";
    for var j in 0 ..< 200 do
      var d := new Dictionary<string, int>();
      d["alpha"] := 1; d["beta"] := 2; d["gamma"] := 3;
      var mx := d.Keys.Where(lambda(x) => x.Length > 0).Max();
      var mn := d.Keys.Skip(0).Min();
      var ea := d.Keys.Take(3).ElementAt(1);
      var si := d.Keys.Where(lambda(x) => x = "beta").Single();
      var la := d.Keys.Concat(d.Keys).Last();
      var ag := d.Keys.Where(lambda(x) => x.Length > 0).Aggregate("", lambda(a, x) => x);
      d := new Dictionary<string, int>();
      d["zz"] := 1;
      saved := mx + mn + ea + si + la + ag;
      if j = 199 then Console.WriteLine(saved); end if;
    end for;
    return 0;
  end Main;
end Program;
