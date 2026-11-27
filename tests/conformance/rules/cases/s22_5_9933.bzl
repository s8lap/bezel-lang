//! case: s22_5_9933
//! doc: spec
//! section: 22.5
//! title: an extension method with two defaulted parameters is called with one named argument at a time
//! rule: Named arguments may appear in any order after positional arguments.
//! cites: 22.5, 26.5, 22.6
//! expect: run
//! output: 19
//!   92
//!   54
//! notes: Harvested from the #9519 review (r43-rev-m216-9519-ff, probe a03). The extension method M
//!   declares a and b with defaults 1 and 2, and each call names the arguments it supplies: b := 9
//!   leaves a at 1 (19), a := 9 leaves b at 2 (92), and both named in the reverse order give 5 and 4
//!   (54). The result is a * 10 + b.
module Conf;

public class K
  public V: int := 3;
end K;

extension K
  public method M(a: int := 1, b: int := 2): int => a * 10 + b;
end;

public class Program
  public static method Main()
    var k := new K();
    Console.WriteLine(k.M(b := 9));
    Console.WriteLine(k.M(a := 9));
    Console.WriteLine(k.M(b := 4, a := 5));
  end Main;
end Program;
